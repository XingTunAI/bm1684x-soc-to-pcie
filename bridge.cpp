#include "image_view.hpp"
#include "json.hpp"
#include <memory>
#include <stdexcept>
#include <string>

namespace {
thread_local std::string last_error;

struct Session {
    YoloV8_det detector;
    cv::VideoCapture capture;
    std::string record;
    int frame = 0;
    int expected = 0;

    Session(const char* model, const char* labels, const char* video, int device)
        : detector(model, labels, device, 0.25f, 0.70f),
          capture(video, cv::CAP_FFMPEG, device) {
        if (detector.batch_size != 1)
            throw std::runtime_error("Expected batch 1");
        if (!capture.isOpened() || !capture.set(cv::CAP_PROP_OUTPUT_YUV, 1) ||
            capture.get(cv::CAP_PROP_OUTPUT_YUV) != 1)
            throw std::runtime_error("Cannot open SOPHON decoder with YUV output");
        expected = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_COUNT));
    }

    bool next() {
        cv::Mat yuv, bgr;
        if (!capture.read(yuv) || yuv.empty()) {
            if (frame == 0 || (expected > 0 && frame < expected))
                throw std::runtime_error("Video ended before expected frame count");
            return false;
        }
        if (cv::bmcv::toMAT(yuv, bgr, false) != BM_SUCCESS)
            throw std::runtime_error("Device YUV to BGR failed");
        ImageView image(bgr);
        std::vector<YoloV8BoxVec> boxes;
        if (detector.Detect({image.value}, boxes) != 0 || boxes.size() != 1)
            throw std::runtime_error("Detection failed");
        nlohmann::json detections = nlohmann::json::array();
        for (const auto& box : boxes.front()) {
            detections.push_back({{"class_id", box.class_id}, {"score", box.score},
                {"xyxy", {box.x1, box.y1, box.x2, box.y2}}});
        }
        record = nlohmann::json{{"frame", frame}, {"detections", detections}}.dump();
        ++frame;
        return true;
    }
};
}

// Call all functions for a session on one thread. No C++ exceptions cross the ABI.
extern "C" void* port_open(const char* model, const char* names, const char* video, int device) {
    try {
        if (!model || !names || !video || device < 0)
            throw std::invalid_argument("Invalid path or device");
        return new Session(model, names, video, device);
    } catch (const std::exception& e) {
        last_error = e.what();
    } catch (...) {
        last_error = "Unknown initialization error";
    }
    return nullptr;
}

// 1 = JSON record, 0 = EOF, -1 = error. Copy before next call or close.
extern "C" int port_next(void* handle, const char** record) {
    try {
        if (!handle || !record) throw std::invalid_argument("Null session or record");
        Session& session = *static_cast<Session*>(handle);
        *record = nullptr;
        if (!session.next()) return 0;
        *record = session.record.c_str();
        return 1;
    } catch (const std::exception& e) {
        last_error = e.what();
    } catch (...) {
        last_error = "Unknown inference error";
    }
    return -1;
}

extern "C" const char* port_error() { return last_error.c_str(); }
extern "C" void port_close(void* handle) { delete static_cast<Session*>(handle); }
