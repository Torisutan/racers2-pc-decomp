#ifndef LR2_RENDERPERFORMANCE_H
#define LR2_RENDERPERFORMANCE_H

// Name from PAL cPS2Renderer::GetPerformanceStats(sGraphicsPerformance&).
// PC 0x4dd240 writes six floats; individual statistic names remain unconfirmed.
struct sGraphicsPerformance {
    float values[6];
};

// PC-only names [inferred]. Constructor 0x4ab9e0 builds two snapshots at
// renderer+0x245e8, each 0x5b0 bytes. The counter constructor is 0x4abe90.
struct sRenderCounter {
    unsigned int first;
    unsigned int second;
    sRenderCounter();
};

struct sRenderPerformanceSnapshot {
    int primitiveCount;
    int frameCount;
    sRenderCounter stateChanges[172];
    sRenderCounter textureChanges[8];
    sRenderCounter finalCounter;
};

struct cPCPerformanceCounters {
    sRenderPerformanceSnapshot current;
    sRenderPerformanceSnapshot previous;
    ~cPCPerformanceCounters();         // empty: 0x004ab54c calls the folded 0x00479030
    void Read(sGraphicsPerformance &); // 0x4dd240, PC's statistics implementation
};

typedef char GraphicsPerformanceSizeCheck[(sizeof(sGraphicsPerformance) == 24) ? 1 : -1];
typedef char RenderCounterSizeCheck[(sizeof(sRenderCounter) == 8) ? 1 : -1];
typedef char RenderPerformanceSnapshotSizeCheck[(sizeof(sRenderPerformanceSnapshot) == 0x5b0) ? 1 : -1];
typedef char PCPerformanceCountersSizeCheck[(sizeof(cPCPerformanceCounters) == 0xb60) ? 1 : -1];

#endif
