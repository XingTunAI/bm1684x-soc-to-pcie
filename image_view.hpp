#pragma once
#include "yolov8_det.hpp"
#include <stdexcept>

// One image at a time. The Mat owns the referenced device pixels.
struct ImageView {
    bm_image value{};
    ImageView(cv::Mat& bgr) {
        if (cv::bmcv::toBMI(bgr, &value, false) != BM_SUCCESS)
            throw std::runtime_error("toBMI failed");
    }
    ImageView(const ImageView&) = delete;
    ImageView& operator=(const ImageView&) = delete;
    ~ImageView() { bm_image_destroy(value); }
};

