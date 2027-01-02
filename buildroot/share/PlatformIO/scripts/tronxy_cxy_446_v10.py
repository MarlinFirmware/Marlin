#
# tronxy_cxy_446_v10.py
# Build customizations for env:TRONXY_CXY_446_V10 and env:TRONXY_CXY_446_V6
#

import pioutil
if pioutil.is_pio_build():

    import marlin, os

    env = pioutil.env

    # The bootloader looks for this name, which depends on the printer
    fw_name = env.GetProjectOption("custom_firmware_name", "fmw_tronxy")

    # Check whether the "update" folder exists
    outpath = f"{env['PROJECT_BUILD_DIR']}/{env['PIOENV']}/update"
    if not os.path.exists(outpath): os.makedirs(outpath)

    # Build the ".hex" file and place in "update" folder
    def output_target_hex():
        hex_path = f"update/{fw_name}.hex"
        hex_long = f"$PROJECT_BUILD_DIR/$PIOENV/{hex_path}"
        env.AddPostAction(
            "$BUILD_DIR/${PROGNAME}.elf",
            env.VerboseAction(" ".join([
                "$OBJCOPY", "-O", "ihex", "-R", ".eeprom",
                "$BUILD_DIR/${PROGNAME}.elf", hex_long
            ]), f"Building {hex_path}")
        )

    # Build the ".bin" file and place in "update" folder
    def output_target_bin():
        bin_path = f"update/{fw_name}.bin"
        bin_long = f"$PROJECT_BUILD_DIR/$PIOENV/{bin_path}"
        env.AddPostAction(
            "$BUILD_DIR/${PROGNAME}.elf",
            env.VerboseAction(" ".join([
                "$OBJCOPY", "-O", "binary", "-R", ".eeprom",
                "$BUILD_DIR/${PROGNAME}.elf", bin_long
            ]), f"Building {bin_path}")
        )

    output_target_hex()
    output_target_bin()
