####################################################
# COHI-Player-Universal
# Tests of the parlioSDR operating mode (mode raw / mode duc)
# V1.2.6, 30.11.2026, RL81
# V1.2.8, 04.12.2026, RL81 live_noise_port added
####################################################

"""
Tests of the parlioSDR operating mode handling (mode raw / mode duc on the control port) of
hwconfig: smisdr and smisdr_iq.

    cd sources && python3 -m unittest discover -s tests -t . -v

The device is a fake parlioSDR on localhost whose control port behaves like main.c of the
firmware: "mode" answers the current mode, "mode duc|raw" switches (raw after an optional
delay), answers with the mode that is active afterwards and ends the data connection; "duc ..."
settings are answered. A plain smiSDR (parlio=False) answers nothing.
"""
import logging
import os
import shutil
import socket
import tempfile
import threading
import time
import unittest

from tests.test_smisdr_offset import FakeDevice, build_upconverter, sb          # noqa: F401  (installs the stand-ins)

import smisdr_iq_backend as sib                                                  # noqa: E402
import smisdr_modes                                                              # noqa: E402

RATE = 250_000


class FakeParlio(FakeDevice):
    def __init__(self, parlio=True, mode="raw", raw_switch_delay=0.0, refuse_duc=False):
        self.parlio, self.mode, self.raw_switch_delay, self.refuse_duc = parlio, mode, raw_switch_delay, refuse_duc
        self.queries = []
        super().__init__()

    def _ctrl_loop(self):
        while not self._stop:
            try:
                conn, _ = self.ctrl_srv.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            with conn:
                conn.settimeout(1.0)
                try:
                    text = conn.recv(256).decode("ascii", "replace")
                except OSError:
                    text = ""
                reply = self._handle(text)
                if reply:
                    try:
                        conn.sendall(reply.encode())
                    except OSError:
                        pass

    def _handle(self, text):
        stripped = text.strip().lower()
        with self._lock:
            (self.queries if stripped == "mode" else self.commands).append(text)
        if not self.parlio:
            return ""
        if stripped == "mode":
            return "mode %s\n" % self.mode
        if stripped.startswith("mode"):
            wanted = stripped[4:].strip()
            if self.refuse_duc and wanted == "duc":
                return "mode %s\n" % self.mode
            if wanted in ("duc", "raw") and wanted != self.mode:
                if wanted == "raw":
                    time.sleep(self.raw_switch_delay)
                self.mode = wanted
            return "mode %s\n" % self.mode
        if stripped.startswith("duc"):
            parts = stripped.split()
            ok = len(parts) >= 3 and parts[1] in ("width", "offset", "gain", "cores", "maxrate")
            return "ok (wirkt ab der naechsten Verbindung)\n" if ok else "duc status | width 8|16 | ...\n"
        if self.mode == "duc" and stripped.startswith(("rate ", "width ")):
            return "ok (duc: ignoriert)\n"
        return ""


class DeviceCase(unittest.TestCase):
    def device(self, **kwargs):
        dev = FakeParlio(**kwargs)
        self.addCleanup(dev.close)
        return dev


# ======================================================================================
class IqModeTest(DeviceCase):
    def play(self, dev, track=(RATE, 1_000_000), **kwargs):
        kwargs.setdefault("control_port", dev.control_port)
        backend = sib.SmisdrIqBackend(address="127.0.0.1", data_port=dev.data_port, **kwargs)
        self.addCleanup(backend.close)
        errors = []
        backend.errorOccurred.connect(errors.append)
        ok = backend.configure_track(*track)
        time.sleep(0.15)
        return backend, ok, errors

    def test_plain_smisdr_is_left_alone(self):
        dev = self.device(parlio=False)
        _, ok, errors = self.play(dev)
        self.assertTrue(ok, errors)
        self.assertEqual(dev.queries, ["mode\n"])                            # asked, no answer
        self.assertEqual(dev.commands, ["width 16\n", "rate 0.5\n"])         # as before

    def test_soft_needs_a_device_with_modes(self):
        dev = self.device(parlio=False)
        _, ok, errors = self.play(dev, iq_dsp="soft")
        self.assertFalse(ok)
        self.assertEqual(len(errors), 1)
        self.assertIn("does not know the command 'mode'", errors[0])
        self.assertEqual(dev.connections, [])

    def test_auto_switches_the_esp32_to_the_soft_duc(self):
        dev = self.device(mode="raw")
        backend, ok, errors = self.play(dev)
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, ["mode duc\n"])                       # no width / rate in duc mode
        self.assertEqual(dev.mode, "duc")
        self.assertEqual(len(dev.connections), 1)                            # connected after the switch
        self.assertEqual(dev.data()[:24], sib.build_init_sequence(1_000_000, RATE))
        self.assertTrue(backend._soft_duc)

    def test_device_already_in_duc_mode_is_not_switched(self):
        dev = self.device(mode="duc")
        _, ok, errors = self.play(dev)
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, [])

    def test_extra_duc_commands_follow_the_switch(self):
        dev = self.device(mode="raw")
        _, ok, errors = self.play(dev, duc_commands=("duc width 8", "duc offset on", "duc gain auto"))
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, ["mode duc\n", "duc width 8\n", "duc offset on\n", "duc gain auto\n"])

    def test_refused_extra_command_is_logged_and_playback_goes_on(self):
        dev = self.device(mode="duc")
        with self.assertLogs("smisdr_modes", level="WARNING") as logs:
            _, ok, errors = self.play(dev, duc_commands=("duc nonsense",))
        self.assertTrue(ok, errors)
        self.assertTrue(any("refused" in line for line in logs.output), logs.output)

    def test_fpga_behind_the_esp32_stays_in_raw_mode(self):
        dev = self.device(mode="raw")
        _, ok, errors = self.play(dev, iq_dsp="fpga")
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, ["width 16\n", "rate 0.5\n"])
        self.assertEqual(dev.mode, "raw")

    def test_fpga_setting_ends_a_soft_duc_session(self):
        dev = self.device(mode="duc")
        _, ok, errors = self.play(dev, iq_dsp="fpga")
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, ["mode raw\n", "width 16\n", "rate 0.5\n"])

    def test_mode_switch_off_and_no_control_port(self):
        dev = self.device(mode="raw")
        _, ok, _ = self.play(dev, mode_switch=False)
        self.assertTrue(ok)
        self.assertEqual((dev.queries, dev.commands), ([], ["width 16\n", "rate 0.5\n"]))
        self.assertEqual(dev.mode, "raw")
        dev2 = self.device(mode="raw")
        backend, ok, _ = self.play(dev2, control_port=None)
        self.assertTrue(ok)
        self.assertEqual((dev2.queries, dev2.commands), ([], []))

    def test_a_device_that_does_not_switch_is_reported(self):
        dev = self.device(mode="raw", refuse_duc=True)
        _, ok, errors = self.play(dev)
        self.assertFalse(ok)
        self.assertIn("did not switch to mode duc", errors[0])
        self.assertEqual(dev.connections, [])

    def test_control_port_not_reachable(self):
        dev = self.device()
        s = socket.socket(); s.bind(("127.0.0.1", 0)); dead = s.getsockname()[1]; s.close()
        _, ok, errors = self.play(dev, control_port=dead)
        self.assertFalse(ok)
        self.assertEqual(len(errors), 1, errors)
        self.assertIn("not reachable", errors[0])

    def test_next_track_does_not_switch_again_and_a_plain_device_is_asked_once(self):
        dev = self.device(mode="raw")
        backend, ok, _ = self.play(dev)
        self.assertTrue(ok)
        self.assertTrue(backend.configure_track(500_000, 1_100_000))         # new parameters
        time.sleep(0.15)
        self.assertEqual(dev.commands, ["mode duc\n"])                       # once
        self.assertEqual(len(dev.connections), 2)
        plain = self.device(parlio=False)
        backend, ok, _ = self.play(plain)
        self.assertTrue(backend.configure_track(500_000, 1_100_000))
        self.assertEqual(plain.queries, ["mode\n"])                          # cached: not asked again
        self.assertEqual(plain.commands, ["width 16\n", "rate 0.5\n", "width 16\n", "rate 1.0\n"])

    def test_the_start_message_names_the_dsp(self):
        for mode, expected in (("raw", "soft DUC of the ESP32"), ("duc", "soft DUC of the ESP32")):
            dev = self.device(mode=mode)
            backend = sib.SmisdrIqBackend(address="127.0.0.1", data_port=dev.data_port,
                                          control_port=dev.control_port)
            self.addCleanup(backend.close)
            messages = []
            backend.infoMessage.connect(messages.append)
            self.assertTrue(backend.configure_track(RATE, 1_000_000))
            self.assertTrue(any(expected in m for m in messages), messages)
        plain = self.device(parlio=False)
        backend = sib.SmisdrIqBackend(address="127.0.0.1", data_port=plain.data_port,
                                      control_port=plain.control_port)
        self.addCleanup(backend.close)
        messages = []
        backend.infoMessage.connect(messages.append)
        backend.configure_track(RATE, 1_000_000)
        self.assertTrue(any("DUC in the FPGA" in m for m in messages), messages)


# ======================================================================================
class RawModeTest(DeviceCase):
    exe = None

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="player_up_")
        cls.exe = build_upconverter(cls.dir)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, True)

    def setUp(self):
        if self.exe is None:
            self.skipTest("no C++ compiler")

    def play(self, dev, **kwargs):
        backend = sb.SmisdrBackend(address="127.0.0.1", data_port=dev.data_port,
                                   control_port=kwargs.pop("control_port", dev.control_port),
                                   rate_setting=5_000_000, upconverter_tool_path=self.exe, **kwargs)
        errors = []
        backend.errorOccurred.connect(errors.append)
        started = time.monotonic()
        ok = backend.configure_track(RATE, 1_000_000)
        elapsed = time.monotonic() - started
        backend._upconverter_process and backend._upconverter_process.stdin.close()
        if backend._pump_thread:
            backend._pump_thread.join(10)
        backend._stop_processes()
        return ok, errors, elapsed

    def test_soft_duc_session_is_ended_before_rf_samples_are_sent(self):
        dev = self.device(mode="duc", raw_switch_delay=0.6)
        ok, errors, elapsed = self.play(dev)
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, ["mode raw\n", "width 8\n", "rate 5.0\n"])
        self.assertEqual(dev.mode, "raw")
        self.assertGreater(elapsed, 0.6)                                     # it waited for the answer

    def test_device_in_raw_mode_and_plain_smisdr_are_not_switched(self):
        dev = self.device(mode="raw")
        ok, errors, _ = self.play(dev)
        self.assertTrue(ok, errors)
        self.assertEqual(dev.commands, ["width 8\n", "rate 5.0\n"])
        plain = self.device(parlio=False)
        ok, errors, _ = self.play(plain)
        self.assertTrue(ok, errors)
        self.assertEqual(plain.commands, ["width 8\n", "rate 5.0\n"])

    def test_mode_switch_off(self):
        dev = self.device(mode="duc")
        ok, errors, _ = self.play(dev, mode_switch=False)
        self.assertTrue(ok, errors)
        self.assertEqual(dev.queries, [])
        self.assertEqual(dev.mode, "duc")

    def test_a_device_that_does_not_switch_is_reported(self):
        class Stubborn(FakeParlio):
            def _handle(self, text):
                reply = super()._handle(text)
                return "mode duc\n" if text.strip().lower() == "mode raw" else reply
        dev = Stubborn(mode="duc")
        self.addCleanup(dev.close)
        ok, errors, _ = self.play(dev)
        self.assertFalse(ok)
        self.assertIn("did not switch to mode raw", errors[0])
        self.assertEqual(dev.connections, [])


# ======================================================================================
class ConfigTest(unittest.TestCase):
    def load(self, **values):
        import player_config
        cfg = player_config.PlayerConfig()
        cfg.hwconfig = values.pop("hwconfig", "smisdr_iq")
        cfg._raw_config = dict(values)
        cfg._load_smisdr_settings()
        return cfg

    def test_defaults(self):
        cfg = self.load()
        self.assertEqual((cfg.smisdr_mode_switch, cfg.smisdr_iq_dsp, cfg.smisdr_duc_commands),
                         (True, "auto", ()))

    def test_values_for_both_hwconfigs(self):
        for hw in ("smisdr_iq", "smisdr"):
            cfg = self.load(hwconfig=hw, smisdr_mode_switch=False, smisdr_iq_dsp="SOFT",
                            smisdr_duc_commands=["duc width 8", " DUC offset on "], smisdr_sample_rate=5)
            self.assertFalse(cfg.smisdr_mode_switch)
            self.assertEqual(cfg.smisdr_iq_dsp, "soft")
            self.assertEqual(cfg.smisdr_duc_commands, ("duc width 8", "DUC offset on"))

    def test_invalid_values_name_the_key(self):
        import player_config
        for key, value in (("smisdr_mode_switch", "yes"), ("smisdr_iq_dsp", "esp"),
                           ("smisdr_duc_commands", ["width 8"]), ("smisdr_duc_commands", 5)):
            with self.assertRaises(player_config.ConfigError, msg=key) as ctx:
                self.load(**{key: value})
            self.assertIn(key, str(ctx.exception))

    def test_factory_passes_the_settings_on(self):
        import backend_factory
        cfg = self.load(smisdr_iq_dsp="fpga", smisdr_mode_switch=False,
                        smisdr_duc_commands=["duc offset on"])
        cfg.live_enabled = False
        for name in ("program_variant", "live_stations_file", "stemlab_live_upconverter_path",
                     "live_control_port", "live_sferics_port", "live_noise_port"):
            if not hasattr(cfg, name):
                setattr(cfg, name, None)
        backend = backend_factory.create_backend(cfg)
        self.assertEqual((backend.mode_switch, backend.iq_dsp, backend.duc_commands),
                         (False, "fpga", ("duc offset on",)))
        cfg.hwconfig = "smisdr"
        cfg.smisdr_mode_switch = False
        cfg.smisdr_sample_rate = 5_000_000
        cfg.smisdr_format, cfg.smisdr_offset = 8, False
        cfg.fl2k_live_gain_shift = 1.5
        cfg.fl2k_cpp_upconverter_path = None
        raw_backend = backend_factory.create_backend(cfg)
        self.assertFalse(raw_backend.mode_switch)

    def test_parsers(self):
        self.assertEqual(smisdr_modes.parse_iq_dsp(None), "auto")
        self.assertEqual(smisdr_modes.parse_duc_commands(None), ())
        self.assertEqual(smisdr_modes.parse_duc_commands("duc width 8"), ("duc width 8",))
        with self.assertRaises(ValueError):
            smisdr_modes.parse_mode_switch("true")


if __name__ == "__main__":
    unittest.main(verbosity=2)
