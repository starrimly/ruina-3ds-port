#pragma once
// Host harness only. No GPU allocation or frame capture.
enum GPU_TEXCOLOR { GPU_A4, GPU_A8, GPU_ETC1, GPU_ETC1A4, GPU_HILO8, GPU_L4,
  GPU_L8, GPU_LA4, GPU_LA8, GPU_RGB565, GPU_RGB8, GPU_RGBA4, GPU_RGBA5551, GPU_RGBA8 };
constexpr int GPU_NEAREST = 0;
struct C3D_Tex { int width, height; GPU_TEXCOLOR fmt; void *data; };
struct Tex3DS_SubTexture { int width, height; float left, right, top, bottom; };
using Tex3DS_Texture = void *;
inline bool C3D_TexInit(C3D_Tex *t, int w, int h, GPU_TEXCOLOR fmt) {
  *t = {w,h,fmt,new unsigned char[w*h]()};
  return true;
}
inline void GSPGPU_FlushDataCache(void *, unsigned) {}
inline void C3D_TexDelete(C3D_Tex *t) {
  delete[] static_cast<unsigned char *>(t->data);
  t->data = nullptr;
}
inline void C3D_TexSetFilter(C3D_Tex *, int, int) {}
inline void Tex3DS_TextureFree(void *) {}
inline void *Tex3DS_TextureImport(const void *data, size_t size, C3D_Tex *tex, void *, bool) {
  if (size < 5) return nullptr;
  const auto *p = static_cast<const unsigned char *>(data);
  tex->width = 8 << (p[2] & 7);
  tex->height = 8 << ((p[2] >> 3) & 7);
  tex->fmt = p[3] == 8 ? GPU_A8 : p[3] == 3 ? GPU_RGB565 : GPU_RGBA8;
  tex->data = tex->fmt == GPU_A8 ? new unsigned char[tex->width * tex->height]() : nullptr;
  return tex;
}
inline const Tex3DS_SubTexture *Tex3DS_GetSubTexture(void *, int) { return nullptr; }
