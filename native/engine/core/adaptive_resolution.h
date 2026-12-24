#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace engine {

// Picks the pixel size the 3D scene is actually rasterised at.
//
// Two independent pressures decide this:
//   * a hard pixel budget, so a 1440p / 4K / 3x-DPR panel does not ask a phone
//     GPU to shade four times the pixels for something that already looks sharp;
//   * a frame-time governor, which drops the scale when the GPU is missing
//     its deadline and raises it again when there is headroom.
//
// Both are pure arithmetic so they can be unit-tested without a GPU or a window.
// The policy never changes the aspect ratio: width and height are scaled by the
// same factor, so the camera projection stays valid.
class AdaptiveResolution {
public:
    // ~2.1 MP: a bit above 1080p. Past this point extra pixels cost real frame
    // time on integrated/mobile GPUs for no visible gain on a 5-7" panel.
    static constexpr double kBudgetPixels = 1920.0 * 1080.0;
    // Never shrink below half resolution; below that the CAD edges go to mush.
    static constexpr float kMinScale = 0.5f;
    // Never upscale past the display's own pixel grid.
    static constexpr float kMaxScale = 1.0f;
    // Frame budget used by the governor. 60 fps = 16.6 ms; leave headroom.
    static constexpr float kTargetFrameMs = 15.0f;
    static constexpr float kHighFrameMs = 21.0f;
    // A vsync-paced 60 Hz device won't reach 9 ms even with ample GPU headroom.
    static constexpr float kLowFrameMs = 17.6f;
    // Scale step per adjustment, and how many frames to wait between them so
    // one slow frame (a shader compile, an asset upload) cannot oscillate it.
    static constexpr float kScaleStep = 0.125f;
    static constexpr int kFramesBetweenAdjust = 30;

    // Scale implied by the pixel budget alone for a view of `width` x `height`
    // physical pixels.
    static float BudgetScale(int width, int height) {
        if (width <= 0 || height <= 0) {
            return 1.0f;
        }
        const double pixels = static_cast<double>(width) * static_cast<double>(height);
        if (pixels <= kBudgetPixels) {
            return 1.0f;
        }
        const double scale = std::sqrt(kBudgetPixels / pixels);
        return static_cast<float>(std::clamp(scale, static_cast<double>(kMinScale),
                                             static_cast<double>(kMaxScale)));
    }

    // Target render size for a view. Both dimensions share one scale so the
    // aspect ratio is preserved exactly; the result is at least 1x1.
    static void TargetSize(int viewWidth, int viewHeight, float scale,
                           int* outWidth, int* outHeight) {
        const float s = std::clamp(scale, kMinScale, kMaxScale);
        const int w = std::max(1, static_cast<int>(std::lround(viewWidth * s)));
        const int h = std::max(1, static_cast<int>(std::lround(viewHeight * s)));
        if (outWidth) *outWidth = w;
        if (outHeight) *outHeight = h;
    }

    // Frame-time governor. `scale` is the scale currently in use, `frameMs` the
    // smoothed frame time. Returns the scale to use from now on.
    static float GovernScale(float scale, float frameMs) {
        if (!(frameMs > 0.0f) || !std::isfinite(frameMs)) {
            return scale;
        }
        if (frameMs > kHighFrameMs) {
            return std::clamp(scale - kScaleStep, kMinScale, kMaxScale);
        }
        if (frameMs < kLowFrameMs) {
            return std::clamp(scale + kScaleStep, kMinScale, kMaxScale);
        }
        return scale;
    }
};

}  // namespace engine
