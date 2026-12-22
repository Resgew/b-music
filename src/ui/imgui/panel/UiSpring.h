#pragma once

#include <algorithm>
#include <cmath>

namespace UiSpring {

    struct Params {
        float mass = 1.0f;
        float stiffness = 150.0f;
        float damping = 21.5f;

        static constexpr Params fromStiffness(float stiffness, float damping, float mass = 1.0f) {
            return {mass, stiffness, damping};
        }

        static Params fromResponse(float response, float dampingRatio, float mass = 1.0f) {
            float safeMass = std::max(1e-4f, mass);
            float omega = 2.0f * 3.14159265f / std::max(0.02f, response);
            float k = omega * omega * safeMass;
            float c = 2.0f * std::max(0.0f, dampingRatio) * omega * safeMass;
            return {safeMass, k, c};
        }
    };

    struct State {
        float value = 0.0f;
        float velocity = 0.0f;

        void snap(float target) {
            value = target;
            velocity = 0.0f;
        }

        bool settled(float target, float posEps = 0.002f, float velEps = 0.02f) const {
            return std::fabs(target - value) < posEps && std::fabs(velocity) < velEps;
        }

        bool step(float target, const Params& p, float dt, float posEps = 0.002f, float velEps = 0.02f) {
            if (dt <= 0.0f) {
                if (settled(target, posEps, velEps)) {
                    snap(target);
                    return false;
                }
                return true;
            }
            float m = std::max(1e-4f, p.mass);
            float k = std::max(1e-4f, p.stiffness);
            float c = std::max(0.0f, p.damping);
            float w0 = std::sqrt(k / m);
            float zeta = c / (2.0f * std::sqrt(k * m));
            float x0 = value - target;
            float v0 = velocity;
            float x = 0.0f;
            float v = 0.0f;
            if (zeta < 0.9995f) {
                float wd = w0 * std::sqrt(1.0f - zeta * zeta);
                float decay = std::exp(-zeta * w0 * dt);
                float c1 = x0;
                float c2 = (v0 + zeta * w0 * x0) / wd;
                float cosT = std::cos(wd * dt);
                float sinT = std::sin(wd * dt);
                x = decay * (c1 * cosT + c2 * sinT);
                v = decay * ((c2 * wd - c1 * zeta * w0) * cosT - (c1 * wd + c2 * zeta * w0) * sinT);
            } else if (std::fabs(zeta - 1.0f) <= 0.0005f) {
                float decay = std::exp(-w0 * dt);
                float c1 = x0;
                float c2 = v0 + w0 * x0;
                x = decay * (c1 + c2 * dt);
                v = decay * (c2 - w0 * (c1 + c2 * dt));
            } else {
                float root = w0 * std::sqrt(zeta * zeta - 1.0f);
                float r1 = -zeta * w0 + root;
                float r2 = -zeta * w0 - root;
                float denom = r1 - r2;
                float c1 = (v0 - r2 * x0) / denom;
                float c2 = x0 - c1;
                float e1 = std::exp(r1 * dt);
                float e2 = std::exp(r2 * dt);
                x = c1 * e1 + c2 * e2;
                v = c1 * r1 * e1 + c2 * r2 * e2;
            }
            value = target + x;
            velocity = v;
            if (settled(target, posEps, velEps)) {
                snap(target);
                return false;
            }
            return true;
        }
    };
}
