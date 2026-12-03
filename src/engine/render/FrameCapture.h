#pragma once

#include <optional>
#include <utility>
#include <vector>

namespace engine::render {

struct CapturedFrame {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

// Optional renderer capability. The next submitted frame can be read as
// tightly packed, top-down RGBA8. An empty image reports a failed readback.
class IFrameCapture {
public:
    virtual ~IFrameCapture() = default;
    virtual bool requestFrameCapture() = 0;
    virtual std::optional<CapturedFrame> takeFrameCapture() = 0;
};

class FrameCaptureState {
public:
    bool request() {
        if (pending_ || result_) return false;
        pending_ = true;
        return true;
    }

    bool pending() const { return pending_; }

    void complete(CapturedFrame frame = {}) {
        if (!pending_) return;
        result_ = std::move(frame);
        pending_ = false;
    }

    std::optional<CapturedFrame> take() { return std::exchange(result_, std::nullopt); }

private:
    bool pending_ = false;
    std::optional<CapturedFrame> result_;
};

} // namespace engine::render
