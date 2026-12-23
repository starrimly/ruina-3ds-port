#pragma once
#include "citro3d.h"
struct C2D_Image { C3D_Tex *tex; Tex3DS_SubTexture *sub; };
struct C2D_ImageTint {};
inline void C2D_PlainImageTint(C2D_ImageTint *, u32, float) {}
inline int drawnGlyphs = 0;
inline void C2D_DrawImageAt(C2D_Image, float, float, float, C2D_ImageTint *, float, float) { ++drawnGlyphs; }
