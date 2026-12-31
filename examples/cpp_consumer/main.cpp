// Installed-package C++17 consumer for Quirewise Vision.
#include <quirewise/vision/vision.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

int main() {
    constexpr std::uint32_t W = 24, H = 16;
    std::array<std::uint8_t, W * H> img{};
    for (std::size_t i = 0; i < img.size(); ++i) img[i] = (i % W) < W / 2 ? 0u : 255u;
    QwiView v{};
    QwvDiagnostic d{};
    QwvGradientMap gm{};
    std::array<float, W * H> gx{}, gy{};
    qwv_diagnostic_init(&d);
    if (qwimg_view_init(&v, img.data(), W, H, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) != QWI_OK) return 1;
    gm.gx = gx.data(); gm.gy = gy.data();
    if (qwv_sobel(&v, &gm, nullptr, &d) != QWV_OK) return 2;
    bool ok = true;
    for (std::size_t i = 0; i < img.size(); ++i) if (gx[i] < -0.5001f || gx[i] > 0.5001f) ok = false;
    const std::size_t col = W / 2 - 1;
    if (std::fabs(static_cast<double>(gx[col]) - 0.5) > 1e-5) ok = false;
    if (!ok) return 3;
    std::cout << "quirewise-vision C++ consumer: " << qwvis_version_string()
              << " abi=" << qwvis_abi_version() << "\n";
    std::cout << "vision C++ consumer passed\n";
    return 0;
}
