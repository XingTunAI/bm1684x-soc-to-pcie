#include <bmlib_runtime.h>
#include <bmruntime_interface.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

struct Runtime {
    bm_handle_t handle = nullptr;
    void* context = nullptr;
    const char** names = nullptr;

    Runtime() = default;
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    ~Runtime() {
        std::free(names);
        if (context) bmrt_destroy(context);
        if (handle) bm_dev_free(handle);
    }
};

void describe(const char* name, const bm_shape_t& shape, bm_data_type_t dtype, float scale) {
    std::cout << "  " << name << " shape=[";
    for (int i = 0; i < shape.num_dims; ++i)
        std::cout << (i ? "," : "") << shape.dims[i];
    std::cout << "] dtype=" << static_cast<int>(dtype) << " scale=" << scale << "\n";
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: inspect_model MODEL DEVICE\n";
        return 2;
    }
    try {
        Runtime r;
        const int device = std::stoi(argv[2]);
        if (device < 0 || bm_dev_request(&r.handle, device) != BM_SUCCESS)
            throw std::runtime_error("bm_dev_request failed");
        bm_misc_info info{};
        if (bm_get_misc_info(r.handle, &info) != BM_SUCCESS)
            throw std::runtime_error("bm_get_misc_info failed");
        std::cout << "device=" << device << " mode=" << int(info.pcie_soc_mode) << "\n";
        r.context = bmrt_create(r.handle);
        if (!r.context || !bmrt_load_bmodel(r.context, argv[1]))
            throw std::runtime_error("Model load failed");
        int count = bmrt_get_network_number(r.context);
        if (count <= 0) throw std::runtime_error("Empty model");
        bmrt_get_network_names(r.context, &r.names);
        if (!r.names) throw std::runtime_error("Missing network names");
        for (int n = 0; n < count; ++n) {
            const auto* net = bmrt_get_network_info(r.context, r.names[n]);
            if (!net) throw std::runtime_error("Missing network info");
            for (int j = 0; j < net->stage_num; ++j) {
                const auto& stage = net->stages[j];
                std::cout << r.names[n] << " stage=" << j << " dynamic=" << net->is_dynamic << "\n";
                for (int i = 0; i < net->input_num; ++i)
                    describe(net->input_names[i], stage.input_shapes[i], net->input_dtypes[i], net->input_scales[i]);
                for (int i = 0; i < net->output_num; ++i)
                    describe(net->output_names[i], stage.output_shapes[i], net->output_dtypes[i], net->output_scales[i]);
            }
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
