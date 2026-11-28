// Keep the parser and rasterizer in the core library so headless tools and
// tests resolve the same implementation as the GUI's bitmap cache.
#define NANOSVG_IMPLEMENTATION
#include "nanosvg/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvg/nanosvgrast.h"
