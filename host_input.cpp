#include "yolov8_det.hpp"
#include <stdexcept>
void run(bm_handle_t handle, YoloV8_det& detector, cv::Mat& frame) {
if (frame.empty() || frame.type() != CV_8UC3 || !frame.isContinuous())
    throw std::invalid_argument("Expected packed contiguous BGR");
int stride[] = {static_cast<int>(frame.step[0])};
bm_image image{};
if (bm_image_create(handle, frame.rows, frame.cols, FORMAT_BGR_PACKED,
                    DATA_TYPE_EXT_1N_BYTE, &image, stride) != BM_SUCCESS)
    throw std::runtime_error("bm_image_create failed");
struct ImageGuard {
    bm_image& image;
    ~ImageGuard() { bm_image_destroy(image); }
} guard{image};
void* planes[] = {frame.data};
if (bm_image_alloc_dev_mem(image, BMCV_IMAGE_FOR_IN) != BM_SUCCESS ||
    bm_image_copy_host_to_device(image, planes) != BM_SUCCESS)
    throw std::runtime_error("Upload failed");
std::vector<YoloV8BoxVec> boxes;
if (detector.Detect({image}, boxes) != 0 || boxes.size() != 1)
    throw std::runtime_error("Detection failed");

std::cout << "upload and inference OK, boxes=" << boxes.front().size() << std::endl;
}
int main(int argc, char** argv) {
    if(argc!=2) return 2;
    bm_handle_t h=nullptr;
    if (bm_dev_request(&h,0)!=BM_SUCCESS) return 3;
    cv::Mat image(1080,1920,CV_8UC3,cv::Scalar(128,128,128));
    YoloV8_det detector(argv[1],"coco.names",0);
    run(h,detector,image);
    bm_dev_free(h);
}
