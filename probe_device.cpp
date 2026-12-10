#include <bmlib_runtime.h>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: probe_device DEVICE_ID\n";
        return 2;
    }
    int id;
    try {
        const std::string arg(argv[1]);
        if (arg.find_first_not_of("0123456789") != std::string::npos) return 2;
        id = std::stoi(arg);
    } catch (const std::exception&) { return 2; }
    bm_handle_t handle = nullptr;
    const auto rc = bm_dev_request(&handle, id);
    if (rc != BM_SUCCESS) {
        std::cerr << "bm_dev_request failed, id=" << id << " rc=" << rc << "\n";
        return 1;
    }
    const int actual = bm_get_devid(handle);
    std::cout << "requested=" << id << " actual=" << actual << "\n";
    bm_dev_free(handle);
    return actual == id ? 0 : 1;
}
