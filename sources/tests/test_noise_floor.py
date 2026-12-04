####################################################
# COHI-Player-Universal
# Tests of the broadband noise floor (live_noise_port)
# V1.2.8, 04.12.2026
####################################################

"""
Tests of the noise floor of the live stations (UDP datagram "SNR_DB[:BW_KHZ]" / "off").

    cd sources && python3 -m unittest discover -s tests -t . -v

The end-to-end tests build the real cohi_native_upconverter and cohi_stemlab_live_upconverter with g++
(skipped without a compiler), run them with two live stations (silent audio = pure carriers), send
noise commands and measure the carrier / noise ratio in a 9 kHz bandwidth of the output spectrum.
They run in real time (the tools are paced), so each one takes a few seconds.
"""
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

import numpy as np

SOURCES = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if SOURCES not in sys.path:
    sys.path.insert(0, SOURCES)

from tests.test_smisdr_offset import build_upconverter                      # noqa: E402,F401  (installs the stand-ins)

NOISE_PORT = 18890
SETTLE_S = 1.3


def build(directory, name):
    src = os.path.join(SOURCES, name + ".cpp")
    exe = os.path.join(directory, name)
    compiler = shutil.which("g++") or shutil.which("c++")
    if compiler is None or not os.path.isfile(src):
        return None
    done = subprocess.run([compiler, "-O2", "-o", exe, src, "-lm", "-lpthread"], capture_output=True)
    return exe if done.returncode == 0 else None


class _Run:
    """a running upconverter tool: silent live audio on two ports, stdout collected in a thread"""

    def __init__(self, command, sample_bytes):
        self.proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL)
        self.sample_bytes = sample_bytes
        self.buf, self.lock, self.stop = bytearray(), threading.Lock(), False
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        threading.Thread(target=self._feed, daemon=True).start()
        threading.Thread(target=self._read, daemon=True).start()

    def _feed(self):
        while not self.stop:
            for port in (15001, 15002):
                self.udp.sendto(bytes([128]) * 250, ("127.0.0.1", port))
            time.sleep(0.01)

    def _read(self):
        while True:
            data = self.proc.stdout.read(1 << 16)
            if not data:
                return
            with self.lock:
                self.buf.extend(data)

    def command(self, text):
        self.udp.sendto(text.encode(), ("127.0.0.1", NOISE_PORT))
        time.sleep(SETTLE_S)

    def tail(self, count):
        with self.lock:
            raw = bytes(self.buf[-count * self.sample_bytes:])
        return raw[: len(raw) // self.sample_bytes * self.sample_bytes]

    def close(self):
        self.stop = True
        self.proc.kill()
        self.proc.wait()


def carrier_to_noise_db(x, fs, f_carrier, floor_centres, offset=0.0, bw=9e3):
    spectrum = np.abs(np.fft.fft(x * np.hanning(len(x)))) ** 2
    freq = np.fft.fftfreq(len(x), 1 / fs) + offset

    def power(c):
        return spectrum[(freq > c - bw / 2) & (freq < c + bw / 2)].sum()

    return 10 * np.log10(power(f_carrier) / np.median([power(c) for c in floor_centres]))


class EndToEndTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="noise_floor_")
        cls.native = build(cls.dir, "cohi_native_upconverter")
        cls.stemlab = build(cls.dir, "cohi_stemlab_live_upconverter")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, True)

    def _check(self, run, analyse, label):
        self.addCleanup(run.close)
        time.sleep(SETTLE_S)
        clean = analyse(run.tail(1 << 20))
        self.assertGreater(clean, 55.0, f"{label}: carrier without noise should be clean")
        for target in (40, 20):
            run.command(str(target))
            self.assertAlmostEqual(analyse(run.tail(1 << 20)), target, delta=1.5, msg=f"{label} {target} dB")
        run.command("off")
        self.assertGreater(analyse(run.tail(1 << 20)), 55.0, f"{label}: off switches the noise off")

    def test_native_upconverter_all_dac_widths(self):
        if self.native is None:
            self.skipTest("no C++ compiler")
        fs = 5e6
        floor = list(np.arange(650e3, 790e3, 10e3)) + list(np.arange(880e3, 1000e3, 10e3))
        for bits in (8, 12, 14):
            command = [self.native, "--sample-rate", "250000", "--center-freq", "1000000",
                       "--target-rate", str(int(fs)), "--output-bits", str(bits), "--output-shift", "6",
                       "--live-channel", "15001:603000:25000", "--live-channel", "15002:828000:25000",
                       "--live-gain-shift", "2", "--live-noise-port", str(NOISE_PORT)]
            run = _Run(command, 1 if bits == 8 else 2)
            dtype = np.int8 if bits == 8 else np.int16

            def analyse(raw, dtype=dtype):
                return carrier_to_noise_db(np.frombuffer(raw, dtype=dtype).astype(float), fs, 603e3, floor)
            if bits == 8:                                   # 8 bit: quantisation noise limits the clean carrier
                self.addCleanup(run.close)
                time.sleep(SETTLE_S)
                for target in (40, 20):
                    run.command(str(target))
                    self.assertAlmostEqual(analyse(run.tail(1 << 20)), target, delta=1.5, msg=f"8 bit {target} dB")
                run.command("off")
            else:
                self._check(run, analyse, f"{bits} bit")
            run.close()

    def test_stemlab_upconverter_complex_baseband(self):
        if self.stemlab is None:
            self.skipTest("no C++ compiler")
        fs, lo = 2.5e6, 700e3
        floor = list(np.arange(450e3, 580e3, 10e3)) + list(np.arange(880e3, 1000e3, 10e3))
        command = [self.stemlab, "--lo-freq", str(int(lo)), "--iq-sample-rate", str(int(fs)),
                   "--live-channel", "15001:603000:25000", "--live-channel", "15002:828000:25000",
                   "--live-noise-port", str(NOISE_PORT)]
        run = _Run(command, 8)

        def analyse(raw):
            v = np.frombuffer(raw, dtype="<f4").astype(float)
            return carrier_to_noise_db(v[0::2] + 1j * v[1::2], fs, 603e3, floor, offset=lo)
        self._check(run, analyse, "stemlab")

    def test_sferics_amplitude_is_limited(self):
        """a huge sferics amplitude must not crash the tool (float -> int32 cast)"""
        if self.native is None:
            self.skipTest("no C++ compiler")
        command = [self.native, "--sample-rate", "250000", "--center-freq", "1000000",
                   "--target-rate", "5000000", "--output-bits", "12", "--output-shift", "6",
                   "--live-channel", "15001:603000:25000", "--live-sferics-port", "18889"]
        run = _Run(command, 2)
        self.addCleanup(run.close)
        time.sleep(SETTLE_S)
        run.udp.sendto(b"1e12:10", ("127.0.0.1", 18889))
        time.sleep(0.6)
        self.assertIsNone(run.proc.poll())


class ConfigTest(unittest.TestCase):
    def load(self, **values):
        import yaml
        import player_config
        directory = tempfile.mkdtemp(prefix="noise_cfg_")
        self.addCleanup(shutil.rmtree, directory, True)
        path = os.path.join(directory, "config_sdr.yaml")
        with open(path, "w") as stream:
            yaml.safe_dump(dict({"filename": directory, "hwconfig": "fl2k"}, **values), stream)
        cfg = player_config.PlayerConfig()
        cfg.CONFIG_FILE, cfg.MEDIA_MOUNT_WAIT_S = path, 0
        cfg.load()
        return cfg

    def test_default_and_values(self):
        self.assertEqual(self.load().live_noise_port, 8890)
        self.assertEqual(self.load(live_noise_port=0).live_noise_port, 0)
        self.assertEqual(self.load(live_noise_port=9000).live_noise_port, 9000)

    def test_invalid_values_name_the_key(self):
        import player_config
        for value in (-1, 70000, "abc"):
            with self.assertRaises(player_config.ConfigError) as ctx:
                self.load(live_noise_port=value)
            self.assertIn("live_noise_port", str(ctx.exception))

    def test_factory_passes_the_port_on(self):
        import backend_factory
        cfg = self.load(fl2k_upconverter="cpp", live_noise_port=8899)
        backend = backend_factory.create_backend(cfg)
        self.assertEqual(backend.live_noise_port, 8899)


if __name__ == "__main__":
    unittest.main()
