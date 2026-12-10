#include "yolov8_det.hpp"
#include "json.hpp"
#include <fstream>
#include <stdexcept>
using json = nlohmann::json;

#include "image_view.hpp"

int main(int argc, char** argv) {
    if (argc != 6) {
        std::cerr << "Usage: detect MODEL CLASSES VIDEO DEVICE OUTPUT.jsonl\n";
        return 2;
    }
    try {
        const int device = std::stoi(argv[4]);
        YoloV8_det detector(argv[1], argv[2], device, 0.25f, 0.70f);
        if (detector.batch_size != 1) throw std::runtime_error("Expected batch 1");
        cv::VideoCapture capture(argv[3], cv::CAP_FFMPEG, device);
        if (!capture.isOpened() || !capture.set(cv::CAP_PROP_OUTPUT_YUV, 1) ||
            capture.get(cv::CAP_PROP_OUTPUT_YUV) != 1)
            throw std::runtime_error("Check SOPHON decoder and device ID");
        std::ofstream records(argv[5]);
        records.exceptions(std::ios::failbit | std::ios::badbit);
        cv::Mat yuv;
        int frame = 0;
        while (capture.read(yuv) && !yuv.empty()) {
            cv::Mat bgr;
            if (cv::bmcv::toMAT(yuv, bgr, false) != BM_SUCCESS)
                throw std::runtime_error("Device YUV to BGR failed");
            ImageView image(bgr);
            std::vector<YoloV8BoxVec> boxes;
            if (detector.Detect({image.value}, boxes) != 0 || boxes.size() != 1)
                throw std::runtime_error("Detection failed");
            json detections = json::array();
            for (const auto& b : boxes.front()) {
                detections.push_back({{"class_id", b.class_id}, {"score", b.score},
                                      {"xyxy", {b.x1, b.y1, b.x2, b.y2}}});
            }
            records << json{{"frame", frame}, {"detections", detections}}.dump() << '\n';
            ++frame;
        }
        records.close();
        std::cout << "frames=" << frame << std::endl;
        return frame ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << std::endl;
        return 1;
    }
}
