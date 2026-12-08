# arm-none-eabi 工具链定义
#
# 工具链来自 MSYS2 的 ucrt64 仓库（pacman -S mingw-w64-ucrt-x86_64-arm-none-eabi-gcc），
# 安装后位于 C:/msys64/ucrt64/bin。若要换成本机其他版本，覆盖 ARM_GCC_ROOT 即可：
#   cmake -DARM_GCC_ROOT=D:/toolchain/bin ...
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(ARM_GCC_ROOT "C:/msys64/ucrt64/bin" CACHE PATH "arm-none-eabi 工具链 bin 目录")

set(CMAKE_C_COMPILER   "${ARM_GCC_ROOT}/arm-none-eabi-gcc.exe")
set(CMAKE_ASM_COMPILER "${ARM_GCC_ROOT}/arm-none-eabi-gcc.exe")
set(CMAKE_OBJCOPY      "${ARM_GCC_ROOT}/arm-none-eabi-objcopy.exe" CACHE FILEPATH "")
set(CMAKE_SIZE         "${ARM_GCC_ROOT}/arm-none-eabi-size.exe" CACHE FILEPATH "")

# 交叉编译时不试运行可执行文件（生成的是裸机 ELF）
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
