####################################################
# COHI-Player-Universal
# V1.2.0, 12.11.2026
# Author: Claus Peter Gallenmiller, cpg-radio@gmx.de
# Modified by radiolab81:
#   V1.1.1, 11.11.2026: UDP field strength control, sferics / lightning simulation (AMWaveSynth protocol)
#   V1.2.6, 30.11.2026: parlioSDR operating mode settings passed on to the smisdr backends
#   V1.2.9, 04.12.2026: live_noise_port passed to the backends
####################################################

import logging

from i18n import tr

logger = logging.getLogger(__name__)

KNOWN_HWCONFIGS = ("stemlab", "fl2k", "smisdr", "smisdr_iq")


def _resolve_fl2k_upconverter(value):
    return value if value in ("native", "cpp") else "ffmpeg"


def create_backend(config):
    logger.info("creating backend for hwconfig=%s ...", config.hwconfig)

    if config.hwconfig == "fl2k":
        resolved_upconverter = _resolve_fl2k_upconverter(config.fl2k_upconverter)
        if resolved_upconverter != config.fl2k_upconverter:
            logger.warning(
                "unknown value fl2k_upconverter='%s' in config_sdr.yaml "
                "(known: ffmpeg, native, cpp) - falling back to 'ffmpeg'",
                config.fl2k_upconverter)

        if resolved_upconverter == "native":
            from fl2k_native_backend import Fl2kNativeBackend
            backend = Fl2kNativeBackend(fl2k_tool_path=config.fl2k_tool_path)
        elif resolved_upconverter == "cpp":
            from fl2k_cpp_backend import Fl2kCppBackend
            backend = Fl2kCppBackend(fl2k_tool_path=config.fl2k_tool_path,
                                      upconverter_tool_path=config.fl2k_cpp_upconverter_path,
                                      live_enabled=config.live_enabled,
                                      live_stations_file=config.live_stations_file,
                                      live_control_port=config.live_control_port,
                                      live_sferics_port=config.live_sferics_port,
                                      live_noise_port=config.live_noise_port,
                                      live_gain_shift=config.fl2k_live_gain_shift)
        else:
            from fl2k_backend import Fl2kBackend
            backend = Fl2kBackend(fl2k_tool_path=config.fl2k_tool_path,
                                   ffmpeg_tool_path=config.ffmpeg_tool_path)
    elif config.hwconfig == "stemlab":
        from stemlab_backend import StemlabBackend
        backend = StemlabBackend(live_enabled=config.live_enabled,
                                  program_variant=config.program_variant,
                                  live_stations_file=config.live_stations_file,
                                  live_upconverter_tool_path=config.stemlab_live_upconverter_path,
                                  live_control_port=config.live_control_port,
                                  live_sferics_port=config.live_sferics_port,
                                  live_noise_port=config.live_noise_port)
    elif config.hwconfig == "smisdr":
        from smisdr_backend import SmisdrBackend
        backend = SmisdrBackend(address=config.smisdr_address,
                                 data_port=config.smisdr_data_port,
                                 control_port=config.smisdr_control_port,
                                 rate_setting=config.smisdr_sample_rate,
                                 sample_format=config.smisdr_format,
                                 offset_binary=config.smisdr_offset,
                                 mode_switch=config.smisdr_mode_switch,
                                 upconverter_tool_path=config.fl2k_cpp_upconverter_path,
                                 live_enabled=config.live_enabled,
                                 live_stations_file=config.live_stations_file,
                                 live_control_port=config.live_control_port,
                                 live_sferics_port=config.live_sferics_port,
                                 live_noise_port=config.live_noise_port,
                                 live_gain_shift=config.fl2k_live_gain_shift)
    elif config.hwconfig == "smisdr_iq":
        from smisdr_iq_backend import SmisdrIqBackend
        backend = SmisdrIqBackend(address=config.smisdr_address,
                                   data_port=config.smisdr_data_port,
                                   control_port=config.smisdr_control_port,
                                   ref_clock_hz=config.smisdr_iq_ref_clock,
                                   mode_switch=config.smisdr_mode_switch,
                                   iq_dsp=config.smisdr_iq_dsp,
                                   duc_commands=config.smisdr_duc_commands,
                                   live_enabled=config.live_enabled,
                                   program_variant=config.program_variant,
                                   live_stations_file=config.live_stations_file,
                                   live_upconverter_tool_path=config.stemlab_live_upconverter_path,
                                   live_control_port=config.live_control_port,
                                   live_sferics_port=config.live_sferics_port,
                                   live_noise_port=config.live_noise_port)
    else:
        raise ValueError(tr("unknown hwconfig '{value}' in config_sdr.yaml (known: {known})").format(
            value=config.hwconfig, known=", ".join(KNOWN_HWCONFIGS)))

    logger.info("backend for hwconfig=%s created", config.hwconfig)
    return backend


def backend_display_name(config):
    if config.hwconfig == "fl2k":
        return f"fl2k / {_resolve_fl2k_upconverter(config.fl2k_upconverter)}"
    if config.hwconfig == "stemlab":
        return "STEMlab"
    if config.hwconfig == "smisdr":
        rate = config.smisdr_sample_rate
        rate_text = "auto" if rate == "auto" else f"{rate / 1e6:g} MSps"
        return f"smisdr / {rate_text}"
    if config.hwconfig == "smisdr_iq":
        return "smisdr_iq / FPGA DUC"
    return config.hwconfig
