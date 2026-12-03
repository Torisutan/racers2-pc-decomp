#ifndef LR2_POINT_H
#define LR2_POINT_H

// sPoint — the engine's 2-float UI/overlay point (position, size, clip corner). PS2 oracle: appears
// only as a parameter type (0 methods), e.g. cOverlay::SetPosition(const sPoint&) /
// cTextString::SetPosition(const sPoint&,int) / cMessageBox::Begin(int,const sPoint&,float) — a pure
// value type. SPINE HEADER: previously defined identically in BuilderCommon.h, MenuItems.h,
// NetworkControl.h and Overlay.cpp; unified here.
struct sPoint { float x, y; };

#endif // LR2_POINT_H
