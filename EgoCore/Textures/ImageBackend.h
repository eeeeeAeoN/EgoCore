#pragma once

#pragma warning(push)
#pragma warning(disable: 4996)
#pragma warning(disable: 4100)
#pragma warning(disable: 4505)

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#undef STB_IMAGE_WRITE_IMPLEMENTATION

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb_image_resize.h"
#undef STB_IMAGE_RESIZE_IMPLEMENTATION

#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"
#undef STB_DXT_IMPLEMENTATION

#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"
#undef STB_TRUETYPE_IMPLEMENTATION

#pragma warning(pop)