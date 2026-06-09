#pragma once

#include "hybridtsrq_types.h"

#include <openvino/openvino.hpp>
#include <string>
#include <vector>

namespace mfx50rt::hybridtsrq {

struct YoloBox {
    float x, y, w, h;     // 像素坐标 (0 ~ width/height)
    float confidence;
    int class_id;          // COCO class: 2=car, 3=motorcycle, 7=truck, 11=plate, 13=sign
};

class YoloDetector {
public:
    YoloDetector();
    ~YoloDetector();

    bool available() const { return model_loaded_; }

    bool init(const std::string& model_xml_path,
             const std::string& device = "CPU",
             float conf_thresh = 0.25f,
             float nms_thresh = 0.45f);

    std::vector<YoloBox> detect(const uint8_t* y_data,
                               int width,
                               int height,
                               int pitch);

    float confidenceThreshold() const { return conf_thresh_; }
    float nmsThreshold() const { return nms_thresh_; }

private:
    std::vector<YoloBox> postprocess(const float* data,
                                     const std::vector<size_t>& shape,
                                     int img_w,
                                     int img_h,
                                     float conf_thresh,
                                     float nms_thresh);

    std::vector<YoloBox> yoloV8PostProcess(const float* output,
                                            int rows,
                                            int cols,
                                            int img_w,
                                            int img_h,
                                            float conf_thresh,
                                            float nms_thresh);

    ov::Tensor preprocessInput(const uint8_t* y_data,
                                int width,
                                int height,
                                int pitch);

    bool model_loaded_ = false;
    float conf_thresh_ = 0.25f;
    float nms_thresh_ = 0.45f;

    int input_w_ = 640;
    int input_h_ = 640;
    int original_w_ = 0;
    int original_h_ = 0;
    float scale_x_ = 1.0f;
    float scale_y_ = 1.0f;
    float pad_x_ = 0.0f;
    float pad_y_ = 0.0f;

    ov::Core core_;
    ov::CompiledModel compiled_model_;
    ov::InferRequest infer_request_;
};

int yoloClassToRoiType(int class_id);

}  // namespace mfx50rt::hybridtsrq
