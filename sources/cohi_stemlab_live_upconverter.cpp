////////////////////////////////////////////////////
// COHI-Player-Universal
// V1.2.0, 12.11.2026
// Author: Claus Peter Gallenmiller, cpg-radio@gmx.de
// Modified by radiolab81:
//   V1.1.1, 11.11.2026: UDP field strength control, sferics / lightning simulation (AMWaveSynth protocol)
//   V1.2.8, 01.12.2026: Added Motorola C-QUAM transmission mode
//   V1.2.9, 04.12.2026: broadband noise floor on its own UDP port (--live-noise-port)
//   V1.2.10, 05.12.2026: noise floor: switchable ITU-R P.372 spectral tilt (3rd UDP field), same model
//                        as AMWaveSynth, realised here as a short complex FIR (see NOISE_TILT_TAPS)
////////////////////////////////////////////////////

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "cquam.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

static constexpr float PEAK_HOLD_DECAY_PER_SAMPLE = 0.9999886622f;

struct LiveChannel {
    int udp_port = 0;
    int sock = -1;

    static constexpr uint32_t RING_SIZE = 1048576;
    std::vector<uint8_t> ring;
    std::atomic<uint32_t> head{0};
    std::atomic<uint32_t> tail{0};

    double samples_per_audio_sample = 1.0;
    double audio_phase = 0.0;

    uint64_t starved_count = 0;
    std::atomic<uint64_t> overflow_count{0};

    float gain = 1.0f;
    float peak_hold = 0.1f;

    double freq_hz = 0.0;
    std::atomic<float> external_gain{1.0f};

    // C-QUAM (Stereo): Ring enthaelt interleaved u8 L,R (2 Byte pro Abtastwert)
    bool cquam = false;
    cquam::Stage cq;
    uint8_t pending_byte = 0;      // nur im Empfangs-Thread: halbes Stereo-Sample
    bool has_pending = false;
};

struct LiveCarrierState {
    std::vector<float> cos_val;
    std::vector<float> sin_val;
    std::vector<float> cos_delta;
    std::vector<float> sin_delta;
    std::vector<float> mod_register;
    std::vector<float> mod_im;       // nur C-QUAM: Quadraturanteil der Huellkurve
    std::vector<float> mod_prev;
    std::vector<float> mod_next;

    void resize(size_t n) {
        cos_val.assign(n, 1.0f);
        sin_val.assign(n, 0.0f);
        cos_delta.assign(n, 1.0f);
        sin_delta.assign(n, 0.0f);
        mod_register.assign(n, 1.0f);
        mod_im.assign(n, 0.0f);
        mod_prev.assign(n, 1.0f);
        mod_next.assign(n, 1.0f);
    }

    void set_frequency(size_t i, double freq_offset_hz, double iq_sample_rate) {
        double angle = 2.0 * M_PI * freq_offset_hz / iq_sample_rate;
        cos_delta[i] = static_cast<float>(std::cos(angle));
        sin_delta[i] = static_cast<float>(std::sin(angle));
    }

    void renormalize() {
        for (size_t i = 0; i < cos_val.size(); ++i) {
            float mag_sq = cos_val[i] * cos_val[i] + sin_val[i] * sin_val[i];
            float correction = 1.5f - 0.5f * mag_sq;
            cos_val[i] *= correction;
            sin_val[i] *= correction;
        }
    }
};

// Steuerport im Protokoll des AMWaveSynth / AMWaveSynthPropagationSimulator:
// UDP-Datagramm als ASCII-Text "FREQ_HZ:GAIN" (z.B. "603000:0.35"). Der Kanal
// wird ueber die Traegerfrequenz gefunden (Toleranz < 1 Hz), GAIN skaliert
// Traeger und Modulation des Senders gemeinsam (1.0 = unveraendert, 0 = aus).
struct LiveControlArgs {
    std::vector<LiveChannel>* channels;
    int port;
    const char* tool_name;
};

void* live_control_receiver(void* arg) {
    LiveControlArgs* ca = static_cast<LiveControlArgs*>(arg);
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        std::fprintf(stderr, "%s: Steuerport %d: Socket konnte nicht angelegt werden\n",
                     ca->tool_name, ca->port);
        return nullptr;
    }
    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(ca->port));
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "%s: Steuerport UDP %d: bind() fehlgeschlagen - "
                     "Sendersteuerung (Feldstaerke) nicht verfuegbar\n", ca->tool_name, ca->port);
        close(sock);
        return nullptr;
    }
    std::fprintf(stderr, "%s: Steuerport UDP %d bereit (Format FREQ_HZ:GAIN)\n",
                 ca->tool_name, ca->port);

    char buf[256];
    bool first_message_logged = false;
    while (true) {
        ssize_t n = recv(sock, buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            usleep(1000);
            continue;
        }
        buf[n] = '\0';
        double freq = 0.0, gain = 0.0;
        if (std::sscanf(buf, "%lf:%lf", &freq, &gain) != 2) continue;
        if (!std::isfinite(gain)) continue;
        if (gain < 0.0) gain = 0.0;
        for (LiveChannel& ch : *ca->channels) {
            if (std::fabs(ch.freq_hz - freq) < 1.0) {
                ch.external_gain.store(static_cast<float>(gain), std::memory_order_relaxed);
                if (!first_message_logged) {
                    std::fprintf(stderr, "%s: erster Steuerbefehl: %.0f Hz -> Gain %.3f\n",
                                 ca->tool_name, ch.freq_hz, gain);
                    first_message_logged = true;
                }
                break;
            }
        }
    }
    return nullptr;
}

// Sferics / Blitzsimulation im Protokoll des AMWaveSynth: UDP-Datagramm
// "AMPLITUDE:DAUER_MS" (z.B. "800:12.5"). Ein Blitz ist ein Rauschburst mit
// exponentiell abklingender Huellkurve (Abfall auf 1 % nach DAUER_MS). Die
// Amplitude ist wie im Original relativ zum Traeger (AMPLITUDE/128 = Spitzenwert
// des Rauschens im Verhaeltnis zu einem Traeger mit Gain 1.0).
std::atomic<float> g_sferics_decay{0.0f};
std::atomic<float> g_sferics_amp{0.0f};   // wird zuletzt geschrieben = "Go"-Signal

struct SfericsArgs {
    int port;
    double rate;
    const char* tool_name;
};

void* sferics_receiver(void* arg) {
    SfericsArgs* sa = static_cast<SfericsArgs*>(arg);
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        std::fprintf(stderr, "%s: Sferics-Port %d: Socket konnte nicht angelegt werden\n",
                     sa->tool_name, sa->port);
        return nullptr;
    }
    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(sa->port));
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "%s: Sferics-Port UDP %d: bind() fehlgeschlagen - "
                     "Blitzsimulation nicht verfuegbar\n", sa->tool_name, sa->port);
        close(sock);
        return nullptr;
    }
    std::fprintf(stderr, "%s: Sferics-Port UDP %d bereit (Format AMPLITUDE:DAUER_MS)\n",
                 sa->tool_name, sa->port);

    char buf[256];
    while (true) {
        ssize_t n = recv(sock, buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            usleep(1000);
            continue;
        }
        buf[n] = '\0';
        double amp = 0.0, decay_ms = 0.0;
        if (std::sscanf(buf, "%lf:%lf", &amp, &decay_ms) != 2) continue;
        if (!std::isfinite(amp) || !std::isfinite(decay_ms) || amp <= 0.0 || decay_ms < 0.0) continue;
        double total_samples = (decay_ms / 1000.0) * sa->rate;
        float decay = static_cast<float>(std::exp(-4.60517 / (total_samples + 1.0)));
        g_sferics_decay.store(decay, std::memory_order_relaxed);
        g_sferics_amp.store(static_cast<float>(amp), std::memory_order_release);
    }
    return nullptr;
}

struct SfericsState {
    float env = 0.0f;
    float amp = 0.0f;
    float decay = 0.0f;
    uint32_t prng = 2463534242u;

    // einmal pro Batch aufrufen: neuen Blitz uebernehmen
    void poll() {
        float trig = g_sferics_amp.load(std::memory_order_acquire);
        if (trig > 0.0f) {
            decay = g_sferics_decay.load(std::memory_order_relaxed);
            amp = trig;
            env = 1.0f;
            g_sferics_amp.store(0.0f, std::memory_order_relaxed);
        }
    }
    // Rauschwert -1..1 (Xorshift32)
    float noise() {
        prng ^= prng << 13;
        prng ^= prng >> 17;
        prng ^= prng << 5;
        return (static_cast<float>(prng & 0xFFFF) - 32768.0f) * (1.0f / 32768.0f);
    }
    void step_env() {
        env *= decay;
        if (env < 3e-4f) env = 0.0f;
    }
};


// Rauschteppich (Band Noise Floor), AMWaveSynth-kompatibles Protokoll auf eigenem UDP-Port:
// Datagramm "SNR_DB[:BW_KHZ]" oder "off". SNR_DB = Traeger/Rausch-Abstand eines unmodulierten
// Traegers mit Gain 1.0 in der Bezugsbandbreite BW_KHZ (Default 9 kHz). Das Rauschen ist weiss
// (Gauss-Naeherung) ueber das gesamte erzeugte Band. g_noise_factor haelt den Rauschpegel
// relativ zur Traegeramplitude 1.0 (komplexes Basisband: sigma(I) = sigma(Q) = sqrt(fs / (2 * bw)) * 10^(-SNR/20)); 0 = aus.
//
// Spektrale Neigung (optional, V1.2.10): Datagramm "SNR_DB[:BW_KHZ[:TILT]]", TILT 0 = weiss (Default,
// ohne 3. Feld wie bisher), 1 = ITU-R P.372. Man-made-Noise faellt dort mit Fam = c - d*log10(f),
// d = 27,7 (Leistungsdichte ~ f^-2,77). Gleiches Modell wie im AMWaveSynth-Modulator: zwei Ein-Pol-
// Tiefpaesse 150 kHz / 400 kHz auf der absoluten HF-Frequenz, SNR-Wert gilt bei 1 MHz.
// Unterschied zum AMWaveSynth: Dieses Tool arbeitet im komplexen Basisband um den LO. Die Tiefpaesse
// liegen bei 0 Hz HF, also ausserhalb des Basisbands (bei -LO); als digitale Ein-Pol-Filter waeren sie
// dort nicht darstellbar (Spiegelung/Periodizitaet). Stattdessen wird die Leistungsdichte
//     g(f) = |H(f)|^2 / |H(1 MHz)|^2 ,  H(f) = 1 / ((1 + j f/150k) * (1 + j f/400k)) ,  f = LO + f_bb
// mit einem kurzen komplexen FIR (NOISE_TILT_TAPS Taps, Hamming-Fenster, Frequenzabtast-Entwurf)
// nachgebildet, der auf das weisse komplexe Rauschen angewendet wird. Das FIR-Design laeuft einmal pro
// Datagramm im Empfangsthread; die Taps werden ueber einen kleinen Ring (NOISE_TILT_SLOTS) an die
// Hauptschleife uebergeben. Kosten: NOISE_TILT_TAPS komplexe MACs je Ausgabesample, nur bei TILT 1.
// Genauigkeit (Abweichung von der Modellkurve im Band, ohne Randbereiche): ca. 0,8 dB rms bei
// LO 1125 kHz / 1250 kS/s; deutlich schlechter nur bei breitem Band, das HF 0 Hz erreicht.
constexpr double NOISE_TILT_FC1_HZ = 150000.0;
constexpr double NOISE_TILT_FC2_HZ = 400000.0;
constexpr double NOISE_TILT_REF_HZ = 1000000.0;
constexpr int    NOISE_TILT_TAPS   = 17;      // ungerade; mehr Taps = genauer, aber mehr CPU
constexpr int    NOISE_TILT_SLOTS  = 4;
constexpr int    NOISE_TILT_FIRMASK = 31;     // Ringpuffer der Eingangswerte (>= NOISE_TILT_TAPS, 2^n)
std::atomic<float> g_noise_factor{0.0f};
std::atomic<float> g_noise_snr_db{1000.0f};   // nur fuer die Log-Ausgabe
std::atomic<int>   g_noise_tilt_slot{-1};     // -1 = weiss, sonst Index der aktuellen Tap-Tabelle
float g_noise_tilt_taps[NOISE_TILT_SLOTS][2 * NOISE_TILT_TAPS];   // je Slot: Re[0..N-1], Im[0..N-1]

// Leistungsdichte-Verlauf des Modells, auf 1 MHz normiert (f = absolute HF-Frequenz in Hz)
static double noise_tilt_shape(double f) {
    auto h2 = [](double x) {
        return 1.0 / ((1.0 + (x / NOISE_TILT_FC1_HZ) * (x / NOISE_TILT_FC1_HZ)) *
                      (1.0 + (x / NOISE_TILT_FC2_HZ) * (x / NOISE_TILT_FC2_HZ)));
    };
    return h2(std::fabs(f)) / h2(NOISE_TILT_REF_HZ);
}

// Komplexen FIR entwerfen: Betragsgang sqrt(g(lo + f_bb)) ueber das Basisband -fs/2..fs/2, linearphasig
// (Gruppenlaufzeit (N-1)/2 Samples, fuer Rauschen ohne Bedeutung), Hamming-Fenster.
static void noise_tilt_design(double lo_freq, double fs, float* taps) {
    const int K = 512;                                       // Frequenzstuetzstellen
    const int N = NOISE_TILT_TAPS;
    const double c = 0.5 * (N - 1);
    std::vector<double> mag(K);
    for (int k = 0; k < K; ++k) {
        const double f_bb = (k - K / 2) * fs / K;
        mag[k] = std::sqrt(noise_tilt_shape(lo_freq + f_bb));
    }
    for (int n = 0; n < N; ++n) {
        double re = 0.0, im = 0.0;
        for (int k = 0; k < K; ++k) {
            const double ph = 2.0 * M_PI * (k - K / 2) * (n - c) / K;   // = 2*pi*f_bb*(n-c)/fs
            re += mag[k] * std::cos(ph);
            im += mag[k] * std::sin(ph);
        }
        const double w = 0.54 - 0.46 * std::cos(2.0 * M_PI * n / (N - 1));
        taps[n]     = static_cast<float>(w * re / K);
        taps[N + n] = static_cast<float>(w * im / K);
    }
}

struct NoiseArgs {
    int port;
    double rate;           // Abtastrate des Mischers (Hz)
    const char* tool_name;
    double lo_freq = 0.0;  // LO-Frequenz (Hz): Bezug des Basisbands auf die absolute HF-Frequenz (Neigung)
};

void* noise_receiver(void* arg) {
    NoiseArgs* na = static_cast<NoiseArgs*>(arg);
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        std::fprintf(stderr, "%s: Rausch-Port %d: Socket konnte nicht angelegt werden\n",
                     na->tool_name, na->port);
        return nullptr;
    }
    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(na->port));
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "%s: Rausch-Port UDP %d: bind() fehlgeschlagen - "
                     "Rauschteppich nicht verfuegbar\n", na->tool_name, na->port);
        close(sock);
        return nullptr;
    }
    std::fprintf(stderr, "%s: Rausch-Port UDP %d bereit (Format SNR_DB[:BW_KHZ[:TILT 0|1]] oder off)\n",
                 na->tool_name, na->port);

    char buf[256];
    bool first_message_logged = false;
    int tilt_next_slot = 0;
    while (true) {
        ssize_t n = recv(sock, buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            usleep(1000);
            continue;
        }
        buf[n] = '\0';
        if (strncasecmp(buf, "off", 3) == 0) {
            g_noise_factor.store(0.0f, std::memory_order_relaxed);
            g_noise_snr_db.store(1000.0f, std::memory_order_relaxed);
            g_noise_tilt_slot.store(-1, std::memory_order_relaxed);
            std::fprintf(stderr, "%s: Rauschteppich aus\n", na->tool_name);
            continue;
        }
        double snr_db = 0.0, bw_khz = 9.0, tilt_v = 0.0;
        int cnt = std::sscanf(buf, "%lf:%lf:%lf", &snr_db, &bw_khz, &tilt_v);
        if (cnt < 1 || !std::isfinite(snr_db)) continue;
        if (cnt < 2 || !std::isfinite(bw_khz)) bw_khz = 9.0;
        // ohne 3. Feld: weisses Rauschen (rueckwaertskompatibel, wie im AMWaveSynth-Modulator)
        const bool tilt = (cnt >= 3 && std::isfinite(tilt_v) && tilt_v > 0.5);
        if (bw_khz < 0.1) bw_khz = 0.1;
        if (snr_db >= 100.0) {                     // >= 100 dB = aus
            g_noise_factor.store(0.0f, std::memory_order_relaxed);
            g_noise_snr_db.store(1000.0f, std::memory_order_relaxed);
            g_noise_tilt_slot.store(-1, std::memory_order_relaxed);
            continue;
        }
        if (snr_db < -20.0) snr_db = -20.0;
        // Weisses Rauschen ueber die Mischerbandbreite -> Leistung in bw_khz herausrechnen
        double factor = std::sqrt(na->rate / (2.0 * bw_khz * 1000.0)) * std::pow(10.0, -snr_db / 20.0);
        if (tilt) {
            // Taps in den naechsten freien Slot schreiben und erst danach veroeffentlichen. Die
            // Normierung steckt im Entwurf (g(1 MHz) = 1), 'factor' bleibt also das weisse Modell.
            tilt_next_slot = (tilt_next_slot + 1) % NOISE_TILT_SLOTS;
            noise_tilt_design(na->lo_freq, na->rate, g_noise_tilt_taps[tilt_next_slot]);
            g_noise_tilt_slot.store(tilt_next_slot, std::memory_order_release);
        } else {
            g_noise_tilt_slot.store(-1, std::memory_order_relaxed);
        }
        g_noise_factor.store(static_cast<float>(factor), std::memory_order_relaxed);
        g_noise_snr_db.store(static_cast<float>(snr_db), std::memory_order_relaxed);
        if (!first_message_logged) {
            std::fprintf(stderr, "%s: erster Rauschbefehl: SNR %.1f dB in %.1f kHz (%s)\n",
                         na->tool_name, snr_db, bw_khz,
                         tilt ? "P.372-Neigung, SNR bei 1 MHz" : "weiss");
            first_message_logged = true;
        }
    }
    return nullptr;
}

struct NoiseState {
    float factor = 0.0f;
    uint32_t prng = 0x9E3779B9u;
    // Neigung (V1.2.10): aktuelle FIR-Taps und Verlauf der letzten Eingangswerte (Ringpuffer)
    bool  tilt = false;
    float tap_re[NOISE_TILT_TAPS] = {}, tap_im[NOISE_TILT_TAPS] = {};
    float hist_re[NOISE_TILT_FIRMASK + 1] = {}, hist_im[NOISE_TILT_FIRMASK + 1] = {};
    unsigned hist_pos = 0;

    // einmal pro Batch aufrufen: aktuellen Pegel (und ggf. Neigungs-Taps) uebernehmen
    void poll() {
        factor = g_noise_factor.load(std::memory_order_relaxed);
        const int slot = g_noise_tilt_slot.load(std::memory_order_acquire);
        tilt = (slot >= 0);
        if (tilt) {
            for (int n = 0; n < NOISE_TILT_TAPS; ++n) {
                tap_re[n] = g_noise_tilt_taps[slot][n];
                tap_im[n] = g_noise_tilt_taps[slot][NOISE_TILT_TAPS + n];
            }
        }
    }
    // Komplexer Rauschwert (Sigma je Komponente = 1 beim weissen Modell, bei Neigung mit
    // Betragsgang sqrt(g(f)) gefiltert). Ersetzt die zwei gauss()-Aufrufe fuer I und Q.
    void next(float& i_out, float& q_out) {
        const float wi = gauss(), wq = gauss();
        if (!tilt) { i_out = wi; q_out = wq; return; }
        hist_pos = (hist_pos + 1) & NOISE_TILT_FIRMASK;
        hist_re[hist_pos] = wi;
        hist_im[hist_pos] = wq;
        float yr = 0.0f, yi = 0.0f;
        for (int n = 0; n < NOISE_TILT_TAPS; ++n) {              // komplexe Faltung y = h * x
            const unsigned idx = (hist_pos - n) & NOISE_TILT_FIRMASK;
            yr += tap_re[n] * hist_re[idx] - tap_im[n] * hist_im[idx];
            yi += tap_re[n] * hist_im[idx] + tap_im[n] * hist_re[idx];
        }
        i_out = yr;
        q_out = yi;
    }
    // Normalverteilter Wert (Sigma = 1): Summe aus 4 gleichverteilten Bytes eines
    // Xorshift32 (Sigma der Summe = 147.8, Mittelwert 510)
    float gauss() {
        prng ^= prng << 13;
        prng ^= prng >> 17;
        prng ^= prng << 5;
        int32_t s = static_cast<int32_t>(prng & 0xFF) + static_cast<int32_t>((prng >> 8) & 0xFF)
                  + static_cast<int32_t>((prng >> 16) & 0xFF) + static_cast<int32_t>(prng >> 24);
        return static_cast<float>(s - 510) * (1.0f / 147.8f);
    }
};

void* live_channel_receiver(void* arg) {
    LiveChannel* ch = static_cast<LiveChannel*>(arg);
    uint8_t buf[4098];
    while (true) {
        // C-QUAM: der Ring muss immer ganze Stereo-Samples (2 Byte) enthalten, sonst
        // vertauschen sich L und R. Ein ungerader Rest eines Datagramms wird fuer das
        // naechste Datagramm aufgehoben.
        size_t off = 0;
        if (ch->cquam && ch->has_pending) {
            buf[0] = ch->pending_byte;
            ch->has_pending = false;
            off = 1;
        }
        ssize_t n = recv(ch->sock, buf + off, 4096, 0);
        if (n > 0) {
            size_t total = off + static_cast<size_t>(n);
            if (ch->cquam && (total & 1u)) {
                ch->pending_byte = buf[total - 1];
                ch->has_pending = true;
                --total;
            }
            uint32_t head = ch->head.load(std::memory_order_relaxed);
            uint32_t tail = ch->tail.load(std::memory_order_acquire);
            uint32_t used = head - tail;
            uint32_t free_space = LiveChannel::RING_SIZE - used;
            size_t to_write = std::min(total, static_cast<size_t>(free_space));
            if (ch->cquam) to_write &= ~static_cast<size_t>(1);

            if (to_write < total) {
                ch->overflow_count.fetch_add(static_cast<uint64_t>(total) - to_write,
                                              std::memory_order_relaxed);
            }

            if (to_write > 0) {
                uint32_t start_idx = head & (LiveChannel::RING_SIZE - 1);
                size_t first_part = std::min(to_write,
                                              static_cast<size_t>(LiveChannel::RING_SIZE - start_idx));
                std::memcpy(&ch->ring[start_idx], buf, first_part);
                if (first_part < to_write) {
                    std::memcpy(&ch->ring[0], buf + first_part, to_write - first_part);
                }
                ch->head.store(head + static_cast<uint32_t>(to_write), std::memory_order_release);
            }
        } else {
            if (off) {                       // Rest zurueckstellen, nichts verlieren
                ch->pending_byte = buf[0];
                ch->has_pending = true;
            }
            usleep(1000);
        }
    }
    return nullptr;
}

struct LiveChannelArg {
    int udp_port = 0;
    double freq_hz = 0.0;
    double audio_rate_hz = 0.0;
    bool cquam = false;          // C-QUAM Stereo (2 x u8 interleaved) statt AM mono
};

struct LiveSetupResult {
    std::vector<LiveChannel> channels;
    LiveCarrierState carrier;
};

LiveSetupResult setup_live_channels(const std::vector<LiveChannelArg>& specs,
                                     double lo_freq, double iq_sample_rate) {
    struct Prepared {
        LiveChannelArg spec;
        int sock;
    };
    std::vector<Prepared> prepared;
    for (const auto& spec : specs) {
        if (spec.cquam && iq_sample_rate < 2.0 * spec.audio_rate_hz) {
            std::fprintf(stderr, "cohi_stemlab_live_upconverter: Live-Kanal Port %d: C-QUAM braucht "
                         "eine I/Q-Abtastrate von mindestens %.0f Hz (aktuell %.0f Hz) - Sender "
                         "uebersprungen\n", spec.udp_port, 2.0 * spec.audio_rate_hz, iq_sample_rate);
            continue;
        }
        int sock = socket(AF_INET, SOCK_DGRAM, 0);
        if (sock < 0) {
            std::fprintf(stderr, "cohi_stemlab_live_upconverter: Live-Kanal Port %d: "
                         "Socket konnte nicht angelegt werden\n", spec.udp_port);
            continue;
        }
        struct sockaddr_in addr;
        std::memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<uint16_t>(spec.udp_port));
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
            std::fprintf(stderr, "cohi_stemlab_live_upconverter: Live-Kanal Port %d: "
                         "bind() fehlgeschlagen, Kanal bleibt stumm\n", spec.udp_port);
            close(sock);
            continue;
        }
        prepared.push_back({spec, sock});
    }

    LiveSetupResult result;
    result.channels = std::vector<LiveChannel>(prepared.size());
    result.carrier.resize(prepared.size());
    for (size_t i = 0; i < prepared.size(); ++i) {
        LiveChannel& ch = result.channels[i];
        ch.ring.resize(LiveChannel::RING_SIZE);
        ch.udp_port = prepared[i].spec.udp_port;
        ch.sock = prepared[i].sock;
        ch.freq_hz = prepared[i].spec.freq_hz;
        ch.cquam = prepared[i].spec.cquam;
        ch.samples_per_audio_sample = iq_sample_rate / prepared[i].spec.audio_rate_hz;

        result.carrier.set_frequency(i, prepared[i].spec.freq_hz - lo_freq, iq_sample_rate);

        pthread_t tid;
        pthread_create(&tid, nullptr, live_channel_receiver, &ch);
        pthread_detach(tid);

        std::fprintf(stderr, "cohi_stemlab_live_upconverter: Live-Kanal auf UDP-Port %d bei "
                     "%.0f Hz (LO-Offset %.0f Hz, Audiorate %.0f Hz, %s)\n",
                     prepared[i].spec.udp_port, prepared[i].spec.freq_hz,
                     prepared[i].spec.freq_hz - lo_freq, prepared[i].spec.audio_rate_hz,
                     prepared[i].spec.cquam ? "C-QUAM Stereo" : "AM Mono");
    }
    return result;
}

struct Args {
    double lo_freq = 0.0;
    double iq_sample_rate = 0.0;
    double modulation_depth = 0.8;
    double live_gain = 1.0;
    int live_control_port = 0;
    int live_sferics_port = 0;
    int live_noise_port = 0;
    std::vector<LiveChannelArg> live_channels;
};

bool parse_live_channel_arg(const std::string& value, LiveChannelArg& out) {
    size_t first_colon = value.find(':');
    size_t second_colon = (first_colon == std::string::npos)
                              ? std::string::npos : value.find(':', first_colon + 1);
    size_t third_colon = (second_colon == std::string::npos)
                              ? std::string::npos : value.find(':', second_colon + 1);
    if (first_colon == std::string::npos || second_colon == std::string::npos) {
        std::fprintf(stderr, "cohi_stemlab_live_upconverter: ungueltiges --live-channel Format "
                     "(erwartet PORT:FREQ_HZ:AUDIO_RATE[:cquam]): %s\n", value.c_str());
        return false;
    }
    try {
        out.udp_port = std::stoi(value.substr(0, first_colon));
        out.freq_hz = std::stod(value.substr(first_colon + 1, second_colon - first_colon - 1));
        if (third_colon == std::string::npos) {
            out.audio_rate_hz = std::stod(value.substr(second_colon + 1));
        } else {
            out.audio_rate_hz = std::stod(value.substr(second_colon + 1,
                                                       third_colon - second_colon - 1));
            std::string mode = value.substr(third_colon + 1);
            for (char& c : mode) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (mode == "cquam") {
                out.cquam = true;
            } else if (mode != "am") {
                std::fprintf(stderr, "cohi_stemlab_live_upconverter: unbekannter Modus '%s' "
                             "(erlaubt: am, cquam)\n", mode.c_str());
                return false;
            }
        }
    } catch (const std::exception&) {
        std::fprintf(stderr, "cohi_stemlab_live_upconverter: ungueltiges --live-channel Format "
                     "(Zahl erwartet): %s\n", value.c_str());
        return false;
    }
    return true;
}

bool parse_args(int argc, char** argv, Args& out) {
    bool have_lo = false, have_rate = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next_value = [&](const char* flag_name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "cohi_stemlab_live_upconverter: %s benoetigt einen Wert\n", flag_name);
                return nullptr;
            }
            return argv[++i];
        };
        if (arg == "--lo-freq") {
            const char* v = next_value("--lo-freq");
            if (!v) return false;
            out.lo_freq = std::stod(v);
            have_lo = true;
        } else if (arg == "--iq-sample-rate") {
            const char* v = next_value("--iq-sample-rate");
            if (!v) return false;
            out.iq_sample_rate = std::stod(v);
            have_rate = true;
        } else if (arg == "--modulation-depth") {
            const char* v = next_value("--modulation-depth");
            if (!v) return false;
            out.modulation_depth = std::stod(v);
        } else if (arg == "--live-gain") {
            const char* v = next_value("--live-gain");
            if (!v) return false;
            out.live_gain = std::stod(v);
        } else if (arg == "--live-control-port") {
            const char* v = next_value("--live-control-port");
            if (!v) return false;
            out.live_control_port = std::atoi(v);
        } else if (arg == "--live-sferics-port") {
            const char* v = next_value("--live-sferics-port");
            if (!v) return false;
            out.live_sferics_port = std::atoi(v);
        } else if (arg == "--live-noise-port") {
            const char* v = next_value("--live-noise-port");
            if (!v) return false;
            out.live_noise_port = std::atoi(v);
        } else if (arg == "--live-channel") {
            const char* v = next_value("--live-channel");
            if (!v) return false;
            LiveChannelArg ch;
            if (!parse_live_channel_arg(v, ch)) return false;
            out.live_channels.push_back(ch);
        } else {
            std::fprintf(stderr, "cohi_stemlab_live_upconverter: unbekannte Option: %s\n", arg.c_str());
            return false;
        }
    }
    if (!have_lo || !have_rate) {
        std::fprintf(stderr, "cohi_stemlab_live_upconverter: --lo-freq und --iq-sample-rate "
                     "sind Pflichtangaben\n");
        return false;
    }
    if (out.live_channels.empty()) {
        std::fprintf(stderr, "cohi_stemlab_live_upconverter: mindestens ein --live-channel "
                     "ist erforderlich (dieses Tool ist reiner Live-Kanal-Mischer, kein "
                     "WAV-Pfad - siehe Datei-Kommentar oben)\n");
        return false;
    }
    return true;
}

int main(int argc, char** argv) {
    Args args;
    if (!parse_args(argc, argv, args)) {
        return 1;
    }

    LiveSetupResult setup = setup_live_channels(args.live_channels, args.lo_freq, args.iq_sample_rate);
    std::vector<LiveChannel>& live_channels = setup.channels;
    LiveCarrierState& carrier = setup.carrier;
    const size_t n_live_channels = live_channels.size();

    if (n_live_channels == 0) {
        std::fprintf(stderr, "cohi_stemlab_live_upconverter: kein einziger Live-Kanal konnte "
                     "eingerichtet werden, breche ab\n");
        return 1;
    }

    LiveControlArgs live_control_args{&live_channels, args.live_control_port,
                                      "cohi_stemlab_live_upconverter"};
    if (args.live_control_port > 0) {
        pthread_t control_tid;
        pthread_create(&control_tid, nullptr, live_control_receiver, &live_control_args);
        pthread_detach(control_tid);
    }

    SfericsArgs sferics_args{args.live_sferics_port, args.iq_sample_rate,
                             "cohi_stemlab_live_upconverter"};
    if (args.live_sferics_port > 0) {
        pthread_t sferics_tid;
        pthread_create(&sferics_tid, nullptr, sferics_receiver, &sferics_args);
        pthread_detach(sferics_tid);
    }
    SfericsState sferics;

    bool any_cquam = false;
    for (const LiveChannel& ch : live_channels) any_cquam = any_cquam || ch.cquam;
    cquam::PilotOscillator pilot_osc;
    pilot_osc.init(args.iq_sample_rate);

    NoiseArgs noise_args{args.live_noise_port, args.iq_sample_rate,
                         "cohi_stemlab_live_upconverter", args.lo_freq};
    if (args.live_noise_port > 0) {
        pthread_t noise_tid;
        pthread_create(&noise_tid, nullptr, noise_receiver, &noise_args);
        pthread_detach(noise_tid);
    }
    NoiseState noise;

    const size_t OUTPUT_BATCH_SIZE = 4096;
    std::vector<float> out_buf(OUTPUT_BATCH_SIZE * 2);

    const auto stream_started_at = std::chrono::steady_clock::now();
    uint64_t samples_emitted = 0;

    auto load_window_started_at = stream_started_at;
    double busy_seconds_in_window = 0.0;
    double audio_seconds_in_window = 0.0;
    double max_batch_seconds_in_window = 0.0;
    constexpr double LOAD_LOG_INTERVAL_S = 10.0;

    while (true) {
        auto batch_started_at = std::chrono::steady_clock::now();
        sferics.poll();
        noise.poll();

        for (size_t out_idx = 0; out_idx < OUTPUT_BATCH_SIZE; ++out_idx) {
            const float pilot = any_cquam ? pilot_osc.next() : 0.0f;
            for (size_t i = 0; i < n_live_channels; ++i) {
                LiveChannel& ch = live_channels[i];
                ch.audio_phase += 1.0;
                if (ch.cquam) {
                    // --- C-QUAM: Stereo, 2 x 8 Bit, Pilot 25 Hz ---------------------
                    if (ch.audio_phase >= ch.samples_per_audio_sample) {
                        ch.audio_phase -= ch.samples_per_audio_sample;
                        uint32_t lhead = ch.head.load(std::memory_order_acquire);
                        uint32_t ltail = ch.tail.load(std::memory_order_relaxed);
                        if (lhead - ltail < 2) {
                            ++ch.starved_count;
                            ch.cq.hold();
                        } else {
                            const float lf = (static_cast<int32_t>(
                                ch.ring[ltail & (LiveChannel::RING_SIZE - 1)]) - 128) / 128.0f;
                            const float rf = (static_cast<int32_t>(
                                ch.ring[(ltail + 1) & (LiveChannel::RING_SIZE - 1)]) - 128) / 128.0f;
                            ch.tail.store(ltail + 2, std::memory_order_release);

                            // gemeinsame AGC fuer beide Kanaele (Stereobild bleibt stabil)
                            float peak = std::max(std::fabs(lf), std::fabs(rf));
                            ch.peak_hold *= PEAK_HOLD_DECAY_PER_SAMPLE;
                            if (peak > ch.peak_hold) {
                                ch.peak_hold = 0.995f * ch.peak_hold + 0.005f * peak;
                            }
                            float target_gain = 0.8f / (ch.peak_hold + 0.001f);
                            ch.gain = 0.998f * ch.gain + 0.002f * target_gain;
                            if (ch.gain > 8.0f) ch.gain = 8.0f;
                            if (ch.gain < 0.1f) ch.gain = 0.1f;
                            ch.cq.push(lf, rf);
                        }
                    }
                    const float t = static_cast<float>(ch.audio_phase / ch.samples_per_audio_sample);
                    float zr, zi;
                    ch.cq.modulate(t, static_cast<float>(args.modulation_depth) * ch.gain, pilot, zr, zi);
                    const float ext = ch.external_gain.load(std::memory_order_relaxed);
                    carrier.mod_register[i] = zr * ext;
                    carrier.mod_im[i] = zi * ext;
                    continue;
                }
                carrier.mod_im[i] = 0.0f;
                if (ch.audio_phase >= ch.samples_per_audio_sample) {
                    ch.audio_phase -= ch.samples_per_audio_sample;
                    carrier.mod_prev[i] = carrier.mod_next[i];

                    uint32_t lhead = ch.head.load(std::memory_order_acquire);
                    uint32_t ltail = ch.tail.load(std::memory_order_relaxed);
                    if (lhead == ltail) {
                        ++ch.starved_count;
                    } else {
                        int32_t raw = static_cast<int32_t>(
                            ch.ring[ltail & (LiveChannel::RING_SIZE - 1)]) - 128;
                        ch.tail.store(ltail + 1, std::memory_order_release);

                        float raw_f = static_cast<float>(raw) / 128.0f;
                        float peak = std::fabs(raw_f);
                        ch.peak_hold *= PEAK_HOLD_DECAY_PER_SAMPLE;
                        if (peak > ch.peak_hold) {
                            ch.peak_hold = 0.995f * ch.peak_hold + 0.005f * peak;
                        }
                        float target_gain = 0.8f / (ch.peak_hold + 0.001f);
                        ch.gain = 0.998f * ch.gain + 0.002f * target_gain;
                        if (ch.gain > 8.0f) ch.gain = 8.0f;
                        if (ch.gain < 0.1f) ch.gain = 0.1f;

                        carrier.mod_next[i] = 1.0f + static_cast<float>(args.modulation_depth)
                                                    * ch.gain * raw_f;
                    }
                }
                float frac = static_cast<float>(ch.audio_phase / ch.samples_per_audio_sample);
                carrier.mod_register[i] = (carrier.mod_prev[i]
                                          + frac * (carrier.mod_next[i] - carrier.mod_prev[i]))
                                         * ch.external_gain.load(std::memory_order_relaxed);
            }

            float i_sum = 0.0f, q_sum = 0.0f;
            for (size_t i = 0; i < n_live_channels; ++i) {
                float new_cos = carrier.cos_val[i] * carrier.cos_delta[i]
                               - carrier.sin_val[i] * carrier.sin_delta[i];
                float new_sin = carrier.sin_val[i] * carrier.cos_delta[i]
                               + carrier.cos_val[i] * carrier.sin_delta[i];
                carrier.cos_val[i] = new_cos;
                carrier.sin_val[i] = new_sin;
                const float mr = carrier.mod_register[i];
                const float mi = carrier.mod_im[i];     // 0 bei AM, Quadraturanteil bei C-QUAM
                i_sum += mr * new_cos - mi * new_sin;
                q_sum += mr * new_sin + mi * new_cos;
            }
            float norm = static_cast<float>(n_live_channels);
            float gain_f = static_cast<float>(args.live_gain);
            if (sferics.env > 0.0f) {
                // komplexes Rauschen (unabhaengig auf I und Q), Amplitude relativ zum Traeger
                float burst_scale = sferics.env * sferics.amp * (1.0f / 128.0f);
                i_sum += sferics.noise() * burst_scale;
                q_sum += sferics.noise() * burst_scale;
                sferics.step_env();
            }
            if (noise.factor > 0.0f) {
                // Rauschteppich: komplexes Rauschen (I und Q unabhaengig), Referenz = Traeger 1.0;
                // vor der Normierung addiert, damit er wie die Traeger skaliert
                float ni, nq;
                noise.next(ni, nq);          // weiss oder (TILT 1) P.372-geneigt
                i_sum += ni * noise.factor;
                q_sum += nq * noise.factor;
            }
            out_buf[2 * out_idx]     = (i_sum / norm) * gain_f;
            out_buf[2 * out_idx + 1] = (q_sum / norm) * gain_f;
        }

        carrier.renormalize();
        pilot_osc.renormalize();

        auto compute_ended_at = std::chrono::steady_clock::now();
        double this_batch_seconds = std::chrono::duration<double>(compute_ended_at - batch_started_at).count();
        busy_seconds_in_window += this_batch_seconds;
        if (this_batch_seconds > max_batch_seconds_in_window) {
            max_batch_seconds_in_window = this_batch_seconds;
        }
        audio_seconds_in_window += static_cast<double>(OUTPUT_BATCH_SIZE) / args.iq_sample_rate;

        samples_emitted += OUTPUT_BATCH_SIZE;
        auto due_at = stream_started_at + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(static_cast<double>(samples_emitted) / args.iq_sample_rate));
        std::this_thread::sleep_until(due_at);

        std::fwrite(out_buf.data(), sizeof(float), OUTPUT_BATCH_SIZE * 2, stdout);
        std::fflush(stdout);

        auto window_check_at = std::chrono::steady_clock::now();
        double elapsed_in_window = std::chrono::duration<double>(window_check_at - load_window_started_at).count();
        if (elapsed_in_window >= LOAD_LOG_INTERVAL_S) {
            double load_percent = (audio_seconds_in_window > 0.0)
                ? (busy_seconds_in_window / audio_seconds_in_window) * 100.0 : 0.0;

            uint64_t total_starved = 0;
            std::string starved_detail;
            uint64_t total_overflow = 0;
            std::string overflow_detail;
            for (LiveChannel& ch : live_channels) {
                total_starved += ch.starved_count;
                if (ch.starved_count > 0) {
                    if (!starved_detail.empty()) starved_detail += ", ";
                    starved_detail += std::to_string(ch.udp_port) + ":"
                                     + std::to_string(ch.starved_count);
                }
                ch.starved_count = 0;

                uint64_t overflow = ch.overflow_count.exchange(0, std::memory_order_relaxed);
                total_overflow += overflow;
                if (overflow > 0) {
                    if (!overflow_detail.empty()) overflow_detail += ", ";
                    overflow_detail += std::to_string(ch.udp_port) + ":" + std::to_string(overflow);
                }
            }
            if (starved_detail.empty()) starved_detail = "keine";
            if (overflow_detail.empty()) overflow_detail = "keine";

            std::fprintf(stderr,
                "cohi_stemlab_live_upconverter: Auslastung %.1f%% (%.3fs Rechenzeit fuer %.3fs "
                "Audio in den letzten %.0fs, %zu Live-Kanaele, groesster Batch %.1fms, "
                "hungrig gesamt: %llu, betroffene Ports (Port:Anzahl): %s, Ueberlauf gesamt: "
                "%llu, betroffene Ports (Port:Anzahl): %s)\n",
                load_percent, busy_seconds_in_window, audio_seconds_in_window,
                elapsed_in_window, n_live_channels, max_batch_seconds_in_window * 1000.0,
                static_cast<unsigned long long>(total_starved), starved_detail.c_str(),
                static_cast<unsigned long long>(total_overflow), overflow_detail.c_str());

            load_window_started_at = window_check_at;
            busy_seconds_in_window = 0.0;
            audio_seconds_in_window = 0.0;
            max_batch_seconds_in_window = 0.0;
        }
    }

    return 0;
}
