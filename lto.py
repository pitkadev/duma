# Apply LTO to the final link and archive tools as well as compilation.
Import("env")
env.ProcessUnFlags("-fno-lto")
env.Append(LINKFLAGS=["-flto"])
env.Replace(AR="xtensa-esp32s3-elf-gcc-ar", RANLIB="xtensa-esp32s3-elf-gcc-ranlib")
