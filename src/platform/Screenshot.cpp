// Saves the screen as a numbered bitmap (PC only, file name [inferred]). Its .obj is 0x004bb1b0..0x004bb632: after
// the last function of Camera.cpp, before the start-up code of Pause.cpp at 0x004bb640.
#include "Screenshot.h"
#include "MathsConstants.h"

sDirectoryName gScreenshotDirectory;
int gScreenshotDirectorySet;

// OG 0x004bb1f0
void SetScreenshotDirectory(const sDirectoryName &directory)
{
    gScreenshotDirectory = directory;
    gScreenshotDirectorySet = 1;
}
