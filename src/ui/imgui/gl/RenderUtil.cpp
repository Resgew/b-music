#include "RenderUtil.h"
#include "../panel/UiRender.h"
#include "../panel/UiKeys.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace RenderUtil {

    uint32_t imColor(uint32_t argb) {
        return ((argb >> 24) & 0xFF) << IM_COL32_A_SHIFT | ((argb >> 16) & 0xFF) << IM_COL32_R_SHIFT |
                ((argb >> 8) & 0xFF) << IM_COL32_G_SHIFT | (argb & 0xFF) << IM_COL32_B_SHIFT;
    }

    static ImVec2 screen(float x, float y) {
        float u = UiRender::unit();
        return ImVec2(x * u, y * u);
    }

    static ImVec2 whiteUv() {
        return ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    }

    static void gradient(float x, float y, float w, float h, uint32_t bottomLeft, uint32_t bottomRight,
                         uint32_t topRight, uint32_t topLeft) {
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        ImVec2 uv = whiteUv();
        dl->PrimReserve(6, 4);
        unsigned int base = dl->_VtxCurrentIdx;
        dl->PrimWriteVtx(screen(x, y + h), uv, imColor(bottomLeft));
        dl->PrimWriteVtx(screen(x + w, y + h), uv, imColor(bottomRight));
        dl->PrimWriteVtx(screen(x + w, y), uv, imColor(topRight));
        dl->PrimWriteVtx(screen(x, y), uv, imColor(topLeft));
        dl->PrimWriteIdx((ImDrawIdx) base);
        dl->PrimWriteIdx((ImDrawIdx) (base + 1));
        dl->PrimWriteIdx((ImDrawIdx) (base + 2));
        dl->PrimWriteIdx((ImDrawIdx) base);
        dl->PrimWriteIdx((ImDrawIdx) (base + 2));
        dl->PrimWriteIdx((ImDrawIdx) (base + 3));
    }

    void gradientH(float x, float y, float w, float h, uint32_t left, uint32_t right) {
        gradient(x, y, w, h, left, right, right, left);
    }

    void gradientV(float x, float y, float w, float h, uint32_t top, uint32_t bottom) {
        gradient(x, y, w, h, bottom, bottom, top, top);
    }

    void triangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color) {
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        ImVec2 uv = whiteUv();
        ImU32 col = imColor(color);
        dl->PrimReserve(3, 3);
        unsigned int base = dl->_VtxCurrentIdx;
        dl->PrimWriteVtx(screen(x1, y1), uv, col);
        dl->PrimWriteVtx(screen(x2, y2), uv, col);
        dl->PrimWriteVtx(screen(x3, y3), uv, col);
        dl->PrimWriteIdx((ImDrawIdx) base);
        dl->PrimWriteIdx((ImDrawIdx) (base + 1));
        dl->PrimWriteIdx((ImDrawIdx) (base + 2));
    }

    void polygon(const std::vector<std::pair<float, float>>& points, uint32_t color) {
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        std::vector<ImVec2> path;
        path.reserve(points.size());
        auto apart = [](const ImVec2& a, const ImVec2& b) { return std::hypot(a.x - b.x, a.y - b.y) > 0.05f; };
        for (const auto& [px, py] : points) {
            ImVec2 point = screen(px, py);
            if (path.empty() || apart(path.back(), point)) {
                path.push_back(point);
            }
        }
        while (path.size() > 1 && !apart(path.front(), path.back())) {
            path.pop_back();
        }
        ImDrawListFlags saved = dl->Flags;
        dl->Flags |= ImDrawListFlags_AntiAliasedFill;
        dl->AddConcavePolyFilled(path.data(), (int) path.size(), imColor(color));
        dl->Flags = saved;
    }

    namespace {
        struct SlabD {
            double x0 = 0.0;
            double y0 = 0.0;
            double x1 = 0.0;
            double y1 = 0.0;
        };

        struct ChainPoint {
            double ix = 0.0;
            double iy = 0.0;
            double ox = 0.0;
            double oy = 0.0;
        };

        struct Pt2 {
            double x = 0.0;
            double y = 0.0;
        };

        std::vector<ChainPoint> buildSlabSide(const std::vector<SlabD>& run, double rad, double aa, bool isRight) {
            constexpr int STEPS = 10;
            constexpr double HALF_PI = 1.5707963267948966;

            std::vector<Pt2> raw;
            raw.reserve(run.size() * 2 + 2);
            raw.push_back({isRight ? run.front().x0 : run.front().x1, run.front().y0});
            for (const SlabD& slab : run) {
                double x = isRight ? slab.x1 : slab.x0;
                raw.push_back({x, slab.y0});
                raw.push_back({x, slab.y1});
            }
            raw.push_back({isRight ? run.back().x0 : run.back().x1, run.back().y1});

            std::vector<Pt2> dedup;
            dedup.reserve(raw.size());
            dedup.push_back(raw.front());
            for (size_t i = 1; i < raw.size(); ++i) {
                if (std::hypot(raw[i].x - dedup.back().x, raw[i].y - dedup.back().y) > 1e-4) {
                    dedup.push_back(raw[i]);
                }
            }
            if (dedup.size() < 3) {
                return {};
            }

            std::vector<Pt2> clean;
            clean.reserve(dedup.size());
            clean.push_back(dedup.front());
            for (size_t i = 1; i + 1 < dedup.size(); ++i) {
                const Pt2& a = clean.back();
                const Pt2& p = dedup[i];
                const Pt2& b = dedup[i + 1];
                double v1x = p.x - a.x;
                double v1y = p.y - a.y;
                double v2x = b.x - p.x;
                double v2y = b.y - p.y;
                double l1 = std::hypot(v1x, v1y);
                double l2 = std::hypot(v2x, v2y);
                if (l1 > 1e-5 && l2 > 1e-5 && std::fabs((v1x * v2y - v1y * v2x) / (l1 * l2)) >= 0.5) {
                    clean.push_back(p);
                }
            }
            clean.push_back(dedup.back());
            if (clean.size() < 3) {
                return {};
            }

            std::vector<ChainPoint> chain;
            chain.reserve((clean.size() - 2) * (STEPS + 1));
            for (size_t i = 1; i + 1 < clean.size(); ++i) {
                const Pt2& a = clean[i - 1];
                const Pt2& p = clean[i];
                const Pt2& b = clean[i + 1];
                double before = std::hypot(p.x - a.x, p.y - a.y);
                double after = std::hypot(b.x - p.x, b.y - p.y);
                if (before <= 1e-6 || after <= 1e-6) {
                    continue;
                }
                double inX = (p.x - a.x) / before;
                double inY = (p.y - a.y) / before;
                double outX = (b.x - p.x) / after;
                double outY = (b.y - p.y) / after;
                double r = std::max(0.0, std::min({rad, before * 0.5, after * 0.5}));
                double cross = inX * outY - inY * outX;
                bool concave = isRight ? (cross < 0.0) : (cross > 0.0);
                double cx = p.x - r * inX + r * outX;
                double cy = p.y - r * inY + r * outY;
                double ro = concave ? std::max(0.0, r - aa) : (r + aa);
                int steps = (r > 0.05 || (!concave && aa > 0.0)) ? STEPS : 0;
                for (int st = 0; st <= steps; ++st) {
                    double ca = 1.0;
                    double sa = 0.0;
                    if (st == steps && steps > 0) {
                        ca = 0.0;
                        sa = 1.0;
                    } else if (st > 0) {
                        double ang = HALF_PI * (double) st / (double) steps;
                        ca = std::cos(ang);
                        sa = std::sin(ang);
                    }
                    double dirX = -outX * ca + inX * sa;
                    double dirY = -outY * ca + inY * sa;
                    double ix = cx + r * dirX;
                    double iy = cy + r * dirY;
                    double ox = cx + ro * dirX;
                    double oy = cy + ro * dirY;
                    if (!chain.empty() && iy < chain.back().iy) {
                        iy = chain.back().iy;
                    }
                    if (chain.empty() || std::hypot(ix - chain.back().ix, iy - chain.back().iy) > 1e-5 ||
                        std::hypot(ox - chain.back().ox, oy - chain.back().oy) > 1e-5) {
                        chain.push_back({ix, iy, ox, oy});
                    }
                }
            }
            return chain;
        }

        double snapY(const std::vector<double>& ys, double y) {
            auto it = std::lower_bound(ys.begin(), ys.end(), y);
            if (it == ys.end()) {
                return ys.back();
            }
            double best = *it;
            if (it != ys.begin()) {
                double prev = *(it - 1);
                if (std::fabs(prev - y) < std::fabs(best - y)) {
                    best = prev;
                }
            }
            return best;
        }

        std::vector<ChainPoint> subdivideChain(const std::vector<ChainPoint>& chain, const std::vector<double>& ys) {
            std::vector<ChainPoint> out;
            out.reserve(chain.size() + ys.size());
            out.push_back(chain.front());
            size_t yi = 0;
            for (size_t k = 0; k + 1 < chain.size(); ++k) {
                const ChainPoint& p0 = chain[k];
                const ChainPoint& p1 = chain[k + 1];
                if (p1.iy > p0.iy) {
                    while (yi < ys.size() && ys[yi] <= p0.iy) {
                        ++yi;
                    }
                    for (size_t j = yi; j < ys.size() && ys[j] < p1.iy; ++j) {
                        double t = (ys[j] - p0.iy) / (p1.iy - p0.iy);
                        out.push_back({p0.ix + (p1.ix - p0.ix) * t, ys[j], p0.ox + (p1.ox - p0.ox) * t,
                                       p0.oy + (p1.oy - p0.oy) * t});
                    }
                }
                out.push_back(p1);
            }
            return out;
        }

        void drawSlabRun(ImDrawList* dl, std::vector<SlabD>& run, double rad, uint32_t color) {
            if (run.empty()) {
                return;
            }
            double aa = std::max(0.0, (double) dl->_FringeScale);
            double halfAA = aa * 0.5;
            double minW = run.front().x1 - run.front().x0;
            for (const SlabD& slab : run) {
                minW = std::min(minW, slab.x1 - slab.x0);
            }
            double minOverlap = minW;
            for (size_t i = 1; i < run.size(); ++i) {
                double overlap = std::min(run[i - 1].x1, run[i].x1) - std::max(run[i - 1].x0, run[i].x0);
                minOverlap = std::min(minOverlap, overlap);
            }
            double dx = std::max(0.0, std::min({halfAA, minW * 0.25, minOverlap * 0.25}));
            double dyTop = std::min(halfAA, (run.front().y1 - run.front().y0) * 0.25);
            double dyBot = std::min(halfAA, (run.back().y1 - run.back().y0) * 0.25);
            for (SlabD& slab : run) {
                slab.x0 += dx;
                slab.x1 -= dx;
            }
            run.front().y0 += dyTop;
            run.back().y1 -= dyBot;
            for (size_t i = 1; i < run.size(); ++i) {
                if (std::fabs(run[i].x0 - run[i - 1].x0) <= 0.05) {
                    run[i].x0 = run[i - 1].x0;
                }
                if (std::fabs(run[i].x1 - run[i - 1].x1) <= 0.05) {
                    run[i].x1 = run[i - 1].x1;
                }
                double midY = (run[i - 1].y1 + run[i].y0) * 0.5;
                run[i - 1].y1 = midY;
                run[i].y0 = midY;
            }

            std::vector<ChainPoint> right = buildSlabSide(run, rad, aa, true);
            std::vector<ChainPoint> left = buildSlabSide(run, rad, aa, false);
            if (right.size() < 2 || left.size() < 2) {
                return;
            }

            std::vector<double> allY;
            allY.reserve(right.size() + left.size());
            for (const ChainPoint& p : right) {
                allY.push_back(p.iy);
            }
            for (const ChainPoint& p : left) {
                allY.push_back(p.iy);
            }
            std::sort(allY.begin(), allY.end());

            constexpr double Y_EPS = 1e-5;
            std::vector<double> ys;
            ys.reserve(allY.size());
            for (double y : allY) {
                if (ys.empty() || y - ys.back() > Y_EPS) {
                    ys.push_back(y);
                }
            }
            if (ys.size() < 2) {
                return;
            }

            for (ChainPoint& p : right) {
                p.iy = snapY(ys, p.iy);
            }
            for (ChainPoint& p : left) {
                p.iy = snapY(ys, p.iy);
            }

            std::vector<ChainPoint> rSub = subdivideChain(right, ys);
            std::vector<ChainPoint> lSub = subdivideChain(left, ys);

            auto samePoint = [](const ChainPoint& a, const ChainPoint& b) {
                return std::hypot(a.ix - b.ix, a.iy - b.iy) <= 1e-5 &&
                        std::hypot(a.ox - b.ox, a.oy - b.oy) <= 1e-5;
            };

            std::vector<ChainPoint> poly;
            poly.reserve(rSub.size() + lSub.size());
            std::vector<unsigned int> rIdx;
            rIdx.reserve(rSub.size());
            for (const ChainPoint& p : rSub) {
                if (!poly.empty() && samePoint(poly.back(), p)) {
                    rIdx.push_back((unsigned int) (poly.size() - 1));
                } else {
                    rIdx.push_back((unsigned int) poly.size());
                    poly.push_back(p);
                }
            }
            std::vector<unsigned int> lIdxRev;
            lIdxRev.reserve(lSub.size());
            for (auto it = lSub.rbegin(); it != lSub.rend(); ++it) {
                if (!poly.empty() && samePoint(poly.back(), *it)) {
                    lIdxRev.push_back((unsigned int) (poly.size() - 1));
                } else {
                    lIdxRev.push_back((unsigned int) poly.size());
                    poly.push_back(*it);
                }
            }
            if (poly.size() > 1 && samePoint(poly.front(), poly.back())) {
                unsigned int lastId = (unsigned int) (poly.size() - 1);
                poly.pop_back();
                for (unsigned int& idx : lIdxRev) {
                    if (idx == lastId) {
                        idx = 0;
                    }
                }
            }
            if (poly.size() < 3) {
                return;
            }
            std::vector<unsigned int> lIdx(lIdxRev.rbegin(), lIdxRev.rend());

            std::vector<std::array<unsigned int, 3>> tris;
            tris.reserve(ys.size() * 2);
            size_t ri = 0;
            size_t li = 0;
            for (size_t k = 0; k + 1 < ys.size(); ++k) {
                double y0 = ys[k];
                while (ri + 1 < rSub.size() && rSub[ri + 1].iy <= y0) {
                    ++ri;
                }
                while (li + 1 < lSub.size() && lSub[li + 1].iy <= y0) {
                    ++li;
                }
                if (ri + 1 >= rSub.size() || li + 1 >= lSub.size()) {
                    break;
                }
                unsigned int tr = rIdx[ri];
                unsigned int br = rIdx[ri + 1];
                unsigned int tl = lIdx[li];
                unsigned int bl = lIdx[li + 1];
                if (tl != tr && tr != br && br != tl) {
                    tris.push_back({tl, tr, br});
                }
                if (tl != br && br != bl && bl != tl) {
                    tris.push_back({tl, br, bl});
                }
            }
            if (tris.empty()) {
                return;
            }

            ImVec2 uv = whiteUv();
            ImU32 col = imColor(color);
            ImU32 colTrans = col & ~IM_COL32_A_MASK;
            if (aa > 0.0) {
                int vtxCount = (int) (poly.size() * 2);
                int idxCount = (int) (tris.size() * 3 + poly.size() * 6);
                dl->PrimReserve(idxCount, vtxCount);
                unsigned int base = dl->_VtxCurrentIdx;
                for (const ChainPoint& p : poly) {
                    dl->PrimWriteVtx(ImVec2((float) p.ix, (float) p.iy), uv, col);
                    dl->PrimWriteVtx(ImVec2((float) p.ox, (float) p.oy), uv, colTrans);
                }
                for (const auto& tri : tris) {
                    dl->PrimWriteIdx((ImDrawIdx) (base + tri[0] * 2));
                    dl->PrimWriteIdx((ImDrawIdx) (base + tri[1] * 2));
                    dl->PrimWriteIdx((ImDrawIdx) (base + tri[2] * 2));
                }
                size_t count = poly.size();
                for (size_t i = 0; i < count; ++i) {
                    size_t j = (i + 1) % count;
                    unsigned int inI = base + (unsigned int) i * 2;
                    unsigned int outI = inI + 1;
                    unsigned int inJ = base + (unsigned int) j * 2;
                    unsigned int outJ = inJ + 1;
                    dl->PrimWriteIdx((ImDrawIdx) inJ);
                    dl->PrimWriteIdx((ImDrawIdx) inI);
                    dl->PrimWriteIdx((ImDrawIdx) outI);
                    dl->PrimWriteIdx((ImDrawIdx) outI);
                    dl->PrimWriteIdx((ImDrawIdx) outJ);
                    dl->PrimWriteIdx((ImDrawIdx) inJ);
                }
            } else {
                int vtxCount = (int) poly.size();
                int idxCount = (int) (tris.size() * 3);
                dl->PrimReserve(idxCount, vtxCount);
                unsigned int base = dl->_VtxCurrentIdx;
                for (const ChainPoint& p : poly) {
                    dl->PrimWriteVtx(ImVec2((float) p.ix, (float) p.iy), uv, col);
                }
                for (const auto& tri : tris) {
                    dl->PrimWriteIdx((ImDrawIdx) (base + tri[0]));
                    dl->PrimWriteIdx((ImDrawIdx) (base + tri[1]));
                    dl->PrimWriteIdx((ImDrawIdx) (base + tri[2]));
                }
            }
        }
    }

    void slabs(const std::vector<Slab>& stack, float radius, uint32_t color) {
        if (stack.empty() || ((color >> 24) & 0xFF) == 0) {
            return;
        }
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        double u = (double) UiRender::unit();
        double rad = std::max(0.0, (double) radius * u);
        std::vector<std::vector<SlabD>> runs;
        for (const Slab& slab : stack) {
            SlabD cur{(double) slab.x0 * u, (double) slab.y0 * u, (double) slab.x1 * u, (double) slab.y1 * u};
            if (cur.x1 <= cur.x0 || cur.y1 <= cur.y0) {
                continue;
            }
            if (!runs.empty()) {
                const SlabD& prev = runs.back().back();
                if (std::min(prev.x1, cur.x1) - std::max(prev.x0, cur.x0) > 1e-3 &&
                    std::fabs(cur.y0 - prev.y1) <= 1.0) {
                    runs.back().push_back(cur);
                    continue;
                }
            }
            runs.push_back({cur});
        }
        for (std::vector<SlabD>& run : runs) {
            drawSlabRun(dl, run, rad, color);
        }
    }

    void smoothTriangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color) {
        float sideA = (float) std::hypot(x3 - x2, y3 - y2);
        float sideB = (float) std::hypot(x1 - x3, y1 - y3);
        float sideC = (float) std::hypot(x2 - x1, y2 - y1);
        float perimeter = sideA + sideB + sideC;
        float area = std::fabs((x2 - x1) * (y3 - y1) - (x3 - x1) * (y2 - y1)) * 0.5f;
        if (perimeter < 1.0E-4f || area < 1.0E-6f) {
            return;
        }
        float centerX = (sideA * x1 + sideB * x2 + sideC * x3) / perimeter;
        float centerY = (sideA * y1 + sideB * y2 + sideC * y3) / perimeter;
        float inradius = 2.0f * area / perimeter;
        float feather = 0.5f / UiRender::pixelScale();
        float inner = std::max(0.0f, inradius - feather) / inradius;
        float outer = (inradius + feather) / inradius;
        float pointX[3] = {x1, x2, x3};
        float pointY[3] = {y1, y2, y3};
        uint32_t clear = color & 0x00FFFFFFu;
        UiRender::flush();
        ImDrawList* dl = UiRender::drawList();
        if (dl == nullptr) {
            return;
        }
        ImVec2 uv = whiteUv();
        ImU32 col = imColor(color);
        ImU32 transparent = imColor(clear);
        dl->PrimReserve(3 + 18, 3 + 18);
        unsigned int base = dl->_VtxCurrentIdx;
        for (int i = 0; i < 3; i++) {
            dl->PrimWriteVtx(screen(centerX + (pointX[i] - centerX) * inner, centerY + (pointY[i] - centerY) * inner),
                             uv, col);
        }
        dl->PrimWriteIdx((ImDrawIdx) base);
        dl->PrimWriteIdx((ImDrawIdx) (base + 1));
        dl->PrimWriteIdx((ImDrawIdx) (base + 2));
        for (int i = 0; i < 3; i++) {
            int next = (i + 1) % 3;
            float innerX0 = centerX + (pointX[i] - centerX) * inner;
            float innerY0 = centerY + (pointY[i] - centerY) * inner;
            float innerX1 = centerX + (pointX[next] - centerX) * inner;
            float innerY1 = centerY + (pointY[next] - centerY) * inner;
            float outerX0 = centerX + (pointX[i] - centerX) * outer;
            float outerY0 = centerY + (pointY[i] - centerY) * outer;
            float outerX1 = centerX + (pointX[next] - centerX) * outer;
            float outerY1 = centerY + (pointY[next] - centerY) * outer;
            unsigned int at = dl->_VtxCurrentIdx;
            dl->PrimWriteVtx(screen(innerX0, innerY0), uv, col);
            dl->PrimWriteVtx(screen(innerX1, innerY1), uv, col);
            dl->PrimWriteVtx(screen(outerX1, outerY1), uv, transparent);
            dl->PrimWriteVtx(screen(innerX0, innerY0), uv, col);
            dl->PrimWriteVtx(screen(outerX1, outerY1), uv, transparent);
            dl->PrimWriteVtx(screen(outerX0, outerY0), uv, transparent);
            for (int k = 0; k < 6; k++) {
                dl->PrimWriteIdx((ImDrawIdx) (at + k));
            }
        }
    }

    uint32_t withAlpha(uint32_t color, int alpha) {
        return (color & 0x00FFFFFFu) | ((uint32_t) alpha << 24);
    }

    uint32_t fade(uint32_t a, uint32_t b, double t) {
        int aa = (a >> 24) & 0xFF, ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
        int ba = (b >> 24) & 0xFF, br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
        int ra = (int) (aa + (ba - aa) * t);
        int rr = (int) (ar + (br - ar) * t);
        int rg = (int) (ag + (bg - ag) * t);
        int rb = (int) (ab + (bb - ab) * t);
        return ((uint32_t) ra << 24) | ((uint32_t) rr << 16) | ((uint32_t) rg << 8) | (uint32_t) rb;
    }

    static std::string prettyName(ImGuiKey key) {
        if (key >= ImGuiKey_A && key <= ImGuiKey_Z) {
            return std::string(1, (char) ('A' + (key - ImGuiKey_A)));
        }
        if (key >= ImGuiKey_0 && key <= ImGuiKey_9) {
            return std::string(1, (char) ('0' + (key - ImGuiKey_0)));
        }
        if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24) {
            return "F" + std::to_string(key - ImGuiKey_F1 + 1);
        }
        if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9) {
            return "NUM " + std::to_string(key - ImGuiKey_Keypad0);
        }
        switch (key) {
            case ImGuiKey_Apostrophe: return "'";
            case ImGuiKey_Comma: return ",";
            case ImGuiKey_Minus: return "-";
            case ImGuiKey_Period: return ".";
            case ImGuiKey_Slash: return "/";
            case ImGuiKey_Semicolon: return ";";
            case ImGuiKey_Equal: return "=";
            case ImGuiKey_LeftBracket: return "[";
            case ImGuiKey_Backslash: return "\\";
            case ImGuiKey_RightBracket: return "]";
            case ImGuiKey_GraveAccent: return "`";
            case ImGuiKey_Space: return "SPACE";
            case ImGuiKey_Enter: return "ENTER";
            case ImGuiKey_Escape: return "ESCAPE";
            case ImGuiKey_Tab: return "TAB";
            case ImGuiKey_Backspace: return "BACKSPACE";
            case ImGuiKey_Insert: return "INSERT";
            case ImGuiKey_Delete: return "DELETE";
            case ImGuiKey_RightArrow: return "RIGHT";
            case ImGuiKey_LeftArrow: return "LEFT";
            case ImGuiKey_DownArrow: return "DOWN";
            case ImGuiKey_UpArrow: return "UP";
            case ImGuiKey_PageUp: return "PAGE UP";
            case ImGuiKey_PageDown: return "PAGE DOWN";
            case ImGuiKey_Home: return "HOME";
            case ImGuiKey_End: return "END";
            case ImGuiKey_CapsLock: return "CAPS LOCK";
            case ImGuiKey_ScrollLock: return "SCROLL LOCK";
            case ImGuiKey_NumLock: return "NUM LOCK";
            case ImGuiKey_PrintScreen: return "PRINT SCREEN";
            case ImGuiKey_Pause: return "PAUSE";
            case ImGuiKey_KeypadDecimal: return "NUM DECIMAL";
            case ImGuiKey_KeypadDivide: return "NUM DIVIDE";
            case ImGuiKey_KeypadMultiply: return "NUM MULTIPLY";
            case ImGuiKey_KeypadSubtract: return "NUM SUBTRACT";
            case ImGuiKey_KeypadAdd: return "NUM ADD";
            case ImGuiKey_KeypadEnter: return "NUM ENTER";
            case ImGuiKey_KeypadEqual: return "NUM EQUAL";
            case ImGuiKey_LeftShift: return "LSHIFT";
            case ImGuiKey_RightShift: return "RSHIFT";
            case ImGuiKey_LeftCtrl: return "LCTRL";
            case ImGuiKey_RightCtrl: return "RCTRL";
            case ImGuiKey_LeftAlt: return "LALT";
            case ImGuiKey_RightAlt: return "RALT";
            case ImGuiKey_LeftSuper: return "LSUPER";
            case ImGuiKey_RightSuper: return "RSUPER";
            case ImGuiKey_Menu: return "MENU";
            default: break;
        }
        return std::string();
    }

    std::string keyName(int key) {
        if (UiKeys::isMouseKey(key)) {
            return UiKeys::mouseKeyName(key);
        }
        if (key <= 0) {
            return "";
        }
        std::string name = prettyName((ImGuiKey) key);
        return name.empty() ? "K" + std::to_string(key) : name;
    }
}
