#pragma once
#include <layer.h>
#include <algorithm>

// Custom ncnn layer: rife.Warp
// Backward warp: dst(y,x) = bilinear_sample(src, x + flow_x(y,x), y + flow_y(y,x))
// bottom_blobs[0] = source image  (w, h, c)
// bottom_blobs[1] = flow field    (w, h, 2)
// top_blobs[0]   = warped output  (w, h, c)

class WarpLayer : public ncnn::Layer {
public:
    WarpLayer() { one_blob_only = false; }

    virtual int forward(const std::vector<ncnn::Mat>& bottom_blobs,
                        std::vector<ncnn::Mat>&       top_blobs,
                        const ncnn::Option&           opt) const override
    {
        const ncnn::Mat& src  = bottom_blobs[0];
        const ncnn::Mat& flow = bottom_blobs[1];

        const int w = src.w;
        const int h = src.h;
        const int c = src.c;

        ncnn::Mat& dst = top_blobs[0];
        dst.create(w, h, c, 4u, 1, opt.blob_allocator);
        if (dst.empty()) return -100;

        const float* flow_x_ptr = flow.channel(0);
        const float* flow_y_ptr = flow.channel(1);

        for (int q = 0; q < c; q++) {
            const float* src_ptr = src.channel(q);
            float*       dst_ptr = dst.channel(q);

            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    const int idx = y * w + x;
                    const float fx = x + flow_x_ptr[idx];
                    const float fy = y + flow_y_ptr[idx];

                    const int x0 = std::max(0, std::min((int)fx,     w - 1));
                    const int x1 = std::max(0, std::min((int)fx + 1, w - 1));
                    const int y0 = std::max(0, std::min((int)fy,     h - 1));
                    const int y1 = std::max(0, std::min((int)fy + 1, h - 1));

                    const float wx = fx - (float)((int)fx);
                    const float wy = fy - (float)((int)fy);

                    const float v00 = src_ptr[y0 * w + x0];
                    const float v01 = src_ptr[y0 * w + x1];
                    const float v10 = src_ptr[y1 * w + x0];
                    const float v11 = src_ptr[y1 * w + x1];

                    dst_ptr[idx] = v00 * (1.f - wx) * (1.f - wy)
                                 + v01 *        wx  * (1.f - wy)
                                 + v10 * (1.f - wx) *        wy
                                 + v11 *        wx  *        wy;
                }
            }
        }

        return 0;
    }

    static ncnn::Layer* layer_creator(void*) { return new WarpLayer(); }
    static void         layer_destroyer(ncnn::Layer* layer, void*) { delete layer; }
};
