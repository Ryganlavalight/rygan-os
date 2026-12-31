// RYGAN's settings for Tiny C. {B} stands for the folder with the compiler, which RYGAN tells it each time.
#define TCC_VERSION "0.9.28rc"
#define TCC_TARGET_X86_64 1
#define CONFIG_TCC_MUSL 1
#define CONFIG_TCC_PREDEFS 1
#define CONFIG_TCCDIR "compiler"
#define CONFIG_TCC_SYSINCLUDEPATHS "{B}/include"
#define CONFIG_TCC_LIBPATHS "{B}/lib"
#define CONFIG_TCC_CRTPREFIX "{B}/lib"
#define CONFIG_TCC_ELFINTERP "none"
