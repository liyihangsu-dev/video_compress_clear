#include "yolo_detector.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <openvino/openvino.hpp>

namespace mfx50rt::hybridtsrq {

namespace {

struct RawBox {
    float x, y, w, h;
    float obj_conf;
    float class_conf;
    int class_id;
};

float boxIou(const RawBox& a, const RawBox& b) {
    float ax0 = a.x - a.w * 0.5f;
    float ay0 = a.y - a.h * 0.5f;
    float ax1 = a.x + a.w * 0.5f;
    float ay1 = a.y + a.h * 0.5f;
    float bx0 = b.x - b.w * 0.5f;
    float by0 = b.y - b.h * 0.5f;
    float bx1 = b.x + b.w * 0.5f;
    float by1 = b.y + b.h * 0.5f;

    float ix0 = std::max(ax0, bx0);
    float iy0 = std::max(ay0, by0);
    float ix1 = std::min(ax1, bx1);
    float iy1 = std::min(ay1, by1);

    float iw = std::max(0.0f, ix1 - ix0);
    float ih = std::max(0.0f, iy1 - iy0);
    float inter = iw * ih;
    float area_a = a.w * a.h;
    float area_b = b.w * b.h;
    float uni = area_a + area_b - inter;
    return uni > 0.0f ? inter / uni : 0.0f;
}

std::vector<RawBox> nms(std::vector<RawBox>& boxes, float nms_thresh) {
    std::sort(boxes.begin(), boxes.end(),
              [](const RawBox& a, const RawBox& b) {
                  return a.class_conf > b.class_conf;
              });

    std::vector<bool> suppressed(boxes.size(), false);
    std::vector<RawBox> result;

    for (size_t i = 0; i < boxes.size(); ++i) {
        if (suppressed[i]) continue;
        result.push_back(boxes[i]);
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            if (!suppressed[j] && boxes[j].class_id == boxes[i].class_id) {
                if (boxIou(boxes[i], boxes[j]) > nms_thresh) {
                    suppressed[j] = true;
                }
            }
        }
    }
    return result;
}

}  // namespace

YoloDetector::YoloDetector() = default;

YoloDetector::~YoloDetector() = default;

bool YoloDetector::init(const std::string& model_xml_path,
                        const std::string& device,
                        float conf_thresh,
                        float nms_thresh) {
    if (model_xml_path.empty()) return false;

    conf_thresh_ = conf_thresh;
    nms_thresh_ = nms_thresh;

    try {
        core_.set_property("CPU", {{ov::inference_precision.name(), "f32"}});

        compiled_model_ = core_.compile_model(model_xml_path, device);
        infer_request_ = compiled_model_.create_infer_request();

        const auto& inputs = compiled_model_.inputs();
        if (!inputs.empty()) {
            const auto& shape = inputs[0].get_shape();
            if (shape.size() == 4) {
                input_h_ = static_cast<int>(shape[2]);
                input_w_ = static_cast<int>(shape[3]);
            }
        }

        model_loaded_ = true;
        return true;
    } catch (const std::exception& e) {
        model_loaded_ = false;
        return false;
    }
}

ov::Tensor YoloDetector::preprocessInput(const uint8_t* y_data,
                                          int width,
                                          int height,
                                          int pitch) {
    original_w_ = width;
    original_h_ = height;

    float scale = std::min(static_cast<float>(input_w_) / width,
                          static_cast<float>(input_h_) / height);
    scale_x_ = scale;
    scale_y_ = scale;

    int resized_w = static_cast<int>(width * scale);
    int resized_h = static_cast<int>(height * scale);
    pad_x_ = (input_w_ - resized_w) / 2.0f;
    pad_y_ = (input_h_ - resized_h) / 2.0f;

    ov::Shape tensor_shape = {1, 3, input_h_, input_w_};
    ov::Tensor input_tensor(ov::element::f32, tensor_shape);
    float* tensor_data = input_tensor.data<float>();

    std::fill(tensor_data, tensor_data + 3 * input_h_ * input_w_, 0.0f);

    for (int dy = 0; dy < resized_h; ++dy) {
        for (int dx = 0; dx < resized_w; ++dx) {
            int sx = dx / scale;
            int sy = dy / scale;
            sx = std::min(width - 1, sx);
            sy = std::min(height - 1, sy);
            float pixel = static_cast<float>(y_data[sy * pitch + sx]);

            int tensor_idx = dy * input_w_ + dx;
            tensor_data[tensor_idx] = pixel;
            tensor_data[tensor_idx + input_h_ * input_w_] = pixel;
            tensor_data[tensor_idx + 2 * input_h_ * input_w_] = pixel;
        }
    }

    return input_tensor;
}

std::vector<YoloBox> YoloDetector::detect(const uint8_t* y_data,
                                          int width,
                                          int height,
                                          int pitch) {
    if (!model_loaded_ || !y_data) return {};

    ov::Tensor input_tensor = preprocessInput(y_data, width, height, pitch);
    infer_request_.set_input_tensor(input_tensor);
    infer_request_.infer();

    const auto& outputs = compiled_model_.outputs();
    if (outputs.empty()) return {};

    const auto& output_tensor = infer_request_.get_output_tensor();
    const float* output_data = output_tensor.data<float>();
    const auto& shape = output_tensor.get_shape();

    int rows = 1, cols = 84;
    if (shape.size() >= 2) {
        rows = static_cast<int>(shape[1]);
        cols = static_cast<int>(shape[2]);
    }

    auto raw_boxes = yoloV8PostProcess(output_data, rows, cols,
                                         input_w_, input_h_,
                                         conf_thresh_, nms_thresh_);

    std::vector<YoloBox> result;
    for (const auto& rb : raw_boxes) {
        YoloBox b;
        float rx = (rb.x - pad_x_) / scale_x_;
        float ry = (rb.y - pad_y_) / scale_y_;
        float rw = rb.w / scale_x_;
        float rh = rb.h / scale_y_;

        b.x = std::max(0.0f, rx - rw * 0.5f);
        b.y = std::max(0.0f, ry - rh * 0.5f);
        b.w = std::min(static_cast<float>(width), rw);
        b.h = std::min(static_cast<float>(height), rh);
        b.confidence = rb.class_conf;
        b.class_id = rb.class_id;
        result.push_back(b);
    }
    return result;
}

std::vector<YoloBox> YoloDetector::yoloV8PostProcess(const float* output,
                                                      int rows,
                                                      int cols,
                                                      int img_w,
                                                      int img_h,
                                                      float conf_thresh,
                                                      float nms_thresh) {
    const int num_classes = cols - 4;
    std::vector<RawBox> all_boxes;

    for (int r = 0; r < rows; ++r) {
        const float* row_ptr = output + r * cols;
        float obj_conf = row_ptr[4];
        if (obj_conf < conf_thresh) continue;

        int max_class_id = 4;
        float max_class_conf = row_ptr[5];
        for (int c = 5; c < cols; ++c) {
            if (row_ptr[c] > max_class_conf) {
                max_class_conf = row_ptr[c];
                max_class_id = c - 4;
            }
        }

        float final_conf = obj_conf * max_class_conf;
        if (final_conf < conf_thresh) continue;

        RawBox box;
        box.x = row_ptr[0];
        box.y = row_ptr[1];
        box.w = row_ptr[2];
        box.h = row_ptr[3];
        box.obj_conf = obj_conf;
        box.class_conf = final_conf;
        box.class_id = max_class_id;
        all_boxes.push_back(box);
    }

    auto filtered = nms(all_boxes, nms_thresh);
    std::vector<YoloBox> result;
    for (const auto& b : filtered) {
        YoloBox yb;
        yb.x = b.x;
        yb.y = b.y;
        yb.w = b.w;
        yb.h = b.h;
        yb.confidence = b.class_conf;
        yb.class_id = b.class_id;
        result.push_back(yb);
    }
    return result;
}

int yoloClassToRoiType(int class_id) {
    switch (class_id) {
        case 11: return 0;  // license plate → StrongRoi (最高保护)
        case  2:             // car
        case  3:             // motorcycle
        case  4:             // airplane
        case  6:             // bus
        case  7: return 1;  // truck → WeakRoi
        case 13: return 2;   // traffic light → EdgeTextureRoi
        default: return -1;
    }
}

}  // namespace mfx50rt::hybridtsrq
