#include "xmas.hpp"
#include "ui.hpp"

using namespace geode::prelude;

namespace {
    ccColor4F col(int r, int g, int b, float a = 1.f) { return { r / 255.f, g / 255.f, b / 255.f, a }; }
    float rnd(float a, float b) { return a + CCRANDOM_0_1() * (b - a); }
    ccColor4F const SNOW = col(240, 246, 255);

    char const* const VERT = R"(
attribute vec4 a_position;
varying vec2 v_pos;
void main() {
    gl_Position = CC_MVPMatrix * a_position;
    v_pos = a_position.xy;
}
)";

    // aurora, bokeh, stars and a running candy cane frame
    char const* const FRAG = R"(
varying vec2 v_pos;
uniform float u_time;
uniform vec2 u_size;
uniform float u_panel;
uniform float u_alpha;

float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }

void main() {
    vec2 uv = v_pos / u_size;
    float t = u_time;

    float w1 = uv.y - 0.72 - 0.09 * sin(uv.x * 6.0 + t * 0.6) - 0.04 * sin(uv.x * 15.0 - t * 0.9);
    float w2 = uv.y - 0.52 - 0.11 * sin(uv.x * 4.0 - t * 0.4) - 0.03 * sin(uv.x * 11.0 + t);
    float rays = 0.75 + 0.25 * sin(uv.x * 70.0 + sin(uv.x * 9.0 + t) * 4.0);
    float a1 = exp(-w1 * w1 * 90.0) * rays;
    float a2 = exp(-w2 * w2 * 60.0) * rays;

    vec3 color = mix(vec3(0.03, 0.09, 0.13), vec3(0.02, 0.03, 0.10), uv.y);
    color += a1 * vec3(0.10, 0.75, 0.45) * 0.55 + a2 * vec3(0.55, 0.15, 0.60) * 0.35;

    vec2 cell = floor(v_pos / 14.0);
    vec2 inside = fract(v_pos / 14.0) - 0.5;
    float seed = hash(cell);
    float star = step(0.90, seed) * smoothstep(0.12, 0.0, length(inside));
    color += star * (0.5 + 0.5 * sin(t * 2.5 + seed * 60.0));

    for (int i = 0; i < 7; i++) {
        float k = float(i);
        vec2 c = vec2(fract(k * 0.37 + 0.02 * sin(t * 0.3 + k)), fract(k * 0.61 - t * 0.015)) * u_size;
        float glow = smoothstep(26.0, 0.0, length(v_pos - c));
        vec3 tint = mod(k, 2.0) < 1.0 ? vec3(1.0, 0.35, 0.3) : vec3(1.0, 0.8, 0.35);
        color += glow * tint * 0.14;
    }

    float alpha = 0.45 * smoothstep(0.25, 1.0, uv.y);
    if (u_panel > 2.5) {
        vec2 q = abs(v_pos - u_size * 0.5) - (u_size * 0.5 - 18.0);
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 18.0;
        vec3 glass = mix(vec3(0.07, 0.05, 0.02), vec3(0.17, 0.12, 0.03), uv.y);
        for (int i = 0; i < 4; i++) {
            float k = float(i);
            vec2 c = vec2(0.5 + 0.42 * sin(t * 0.27 + k * 1.9), 0.5 + 0.38 * cos(t * 0.21 + k * 2.7)) * u_size;
            vec2 away = v_pos - c;
            glass += vec3(1.0, 0.76, 0.08) * exp(-dot(away, away) / 3400.0) * 0.17;
        }
        float shine = exp(-pow((uv.x + uv.y * 0.6 - 0.55 - 0.12 * sin(t * 0.4)) * 9.0, 2.0));
        glass += shine * 0.07 + smoothstep(0.75, 1.0, uv.y) * 0.08;
        float rim = smoothstep(-2.6, -1.0, d);
        glass = mix(glass, vec3(1.0, 0.90, 0.45), rim * (0.45 + 0.4 * uv.y));
        glass += vec3(1.0, 0.85, 0.3) * exp(min(d, 0.0) * 0.2) * 0.14;
        float a = mix(0.88, 1.0, rim) * (1.0 - smoothstep(-1.0, 0.5, d));
        gl_FragColor = vec4(glass, a * u_alpha);
        return;
    }
    if (u_panel > 1.5) {
        vec2 q = abs(v_pos - u_size * 0.5) - (u_size * 0.5 - 20.0);
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 20.0;
        // slow ripples bend everything behind the glass
        vec2 p = v_pos + 9.0 * vec2(sin(v_pos.y * 0.025 + t * 0.7), cos(v_pos.x * 0.021 - t * 0.55));
        vec3 glass = mix(vec3(0.13, 0.07, 0.01), vec3(0.27, 0.16, 0.02), p.y / u_size.y);
        float field = 0.0;
        for (int i = 0; i < 5; i++) {
            float k = float(i);
            vec2 c = vec2(0.5 + 0.40 * sin(t * (0.17 + k * 0.03) + k * 2.1), 0.5 + 0.36 * cos(t * (0.23 - k * 0.02) + k * 1.3)) * u_size;
            vec2 away = p - c;
            field += (1500.0 + k * 260.0) / (dot(away, away) + 500.0);
        }
        float blob = smoothstep(0.75, 1.35, field);
        vec3 banana = mix(vec3(1.0, 0.48, 0.03), vec3(1.0, 0.85, 0.10), 0.5 + 0.5 * sin(p.x * 0.012 + t * 0.5));
        glass = mix(glass, banana * 0.55, blob * 0.60);
        glass += vec3(1.0, 0.95, 0.65) * smoothstep(0.22, 0.0, abs(field - 1.05)) * 0.16;
        float sweep = exp(-pow((uv.x + uv.y * 0.55 - fract(t * 0.09) * 2.6 + 0.4) * 8.0, 2.0));
        glass += sweep * 0.10 + smoothstep(0.72, 1.0, uv.y) * 0.11;
        float rim = smoothstep(-2.8, -0.8, d);
        glass = mix(glass, vec3(1.0, 0.93, 0.55), rim * (0.40 + 0.45 * uv.y));
        glass += vec3(1.0, 0.72, 0.15) * exp(min(d, 0.0) * 0.14) * 0.20;
        float a = mix(0.90, 1.0, rim) * (1.0 - smoothstep(-1.0, 0.5, d));
        gl_FragColor = vec4(glass, a * u_alpha);
        return;
    }
    if (u_panel > 0.5) {
        vec2 q = abs(v_pos - u_size * 0.5) - (u_size * 0.5 - 12.0);
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 12.0;
        alpha = 0.97 * (1.0 - smoothstep(-1.0, 0.5, d));
        float frame = smoothstep(-6.0, -5.0, d) * (1.0 - smoothstep(-1.0, 0.0, d));
        float stripe = step(0.5, fract((v_pos.x + v_pos.y) / 16.0 - t * 0.6));
        color = mix(color, mix(vec3(0.86, 0.10, 0.16), vec3(0.97), stripe), frame);
        color += exp(-abs(d + 8.0) * 0.35) * vec3(1.0, 0.75, 0.3) * (0.18 + 0.07 * sin(t * 3.0));
    }
    gl_FragColor = vec4(color, alpha * u_alpha);
}
)";

    class Sky : public CCNodeRGBA {
        CCGLProgram* m_shader = nullptr;
        float m_time = 0;
        float m_panel = 0;
        GLint m_uTime = 0, m_uSize = 0, m_uPanel = 0, m_uAlpha = 0;

        bool setup(CCSize size, float panel) {
            if (!CCNodeRGBA::init()) return false;
            this->setContentSize(size);
            m_panel = panel;
            auto shader = new CCGLProgram();
            if (!shader->initWithVertexShaderByteArray(VERT, FRAG)) { shader->release(); return false; }
            shader->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
            if (!shader->link()) { shader->release(); return false; }
            shader->updateUniforms();
            m_shader = shader;
            m_uTime = shader->getUniformLocationForName("u_time");
            m_uSize = shader->getUniformLocationForName("u_size");
            m_uPanel = shader->getUniformLocationForName("u_panel");
            m_uAlpha = shader->getUniformLocationForName("u_alpha");
            this->scheduleUpdate();
            return true;
        }
        void update(float dt) override { m_time += dt; }
        void draw() override {
            auto size = this->getContentSize();
            GLfloat const quad[8] = { 0, 0, size.width, 0, 0, size.height, size.width, size.height };
            m_shader->use();
            m_shader->setUniformsForBuiltins();
            m_shader->setUniformLocationWith1f(m_uTime, m_time);
            m_shader->setUniformLocationWith2f(m_uSize, size.width, size.height);
            m_shader->setUniformLocationWith1f(m_uPanel, m_panel);
            m_shader->setUniformLocationWith1f(m_uAlpha, this->getOpacity() / 255.f);
            ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, quad);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }

    public:
        ~Sky() override { CC_SAFE_RELEASE(m_shader); }
        static Sky* create(CCSize size, float panel) {
            auto ret = new Sky();
            if (ret->setup(size, panel)) { ret->autorelease(); return ret; }
            delete ret;
            return nullptr;
        }
    };

    // a top edge that collects snow
    struct Ledge { float x, y, w, round; std::vector<float> h; float max; };
    struct Flake { float x, y, r, speed, phase; };

    class Snow : public CCNode {
        CCDrawNode* m_back = nullptr;
        CCDrawNode* m_still = nullptr;
        CCDrawNode* m_pen = nullptr;
        CCDrawNode* m_front = nullptr;
        std::vector<Flake> m_flakes;
        std::vector<Ledge> m_ledges;
        CCSize m_win;
        float m_time = 0;
        bool m_scanned = false;

        static constexpr float STEP = 3.f;

        void ledge(float x, float y, float w, float max, float round = 0) {
            m_ledges.push_back({ x, y, w, round, std::vector<float>(static_cast<size_t>(w / STEP) + 1, 0.f), max });
        }

        // buttons, texts and progress bars of the parent all become ledges
        void scan(CCNode* n, int depth) {
            if (!n || n == this || !n->isVisible() || depth > 8) return;
            auto size = n->getContentSize();
            bool button = typeinfo_cast<CCMenuItem*>(n);
            bool text = typeinfo_cast<CCLabelBMFont*>(n) && size.width * n->getScale() > 24.f;
            bool bar = typeinfo_cast<CCSprite*>(n) && size.width > 120.f && size.height < 30.f;
            if ((button || text || bar) && n->getParent()) {
                auto box = n->boundingBox();
                auto a = this->convertToNodeSpace(n->getParent()->convertToWorldSpace({ box.getMinX(), box.getMinY() }));
                auto b = this->convertToNodeSpace(n->getParent()->convertToWorldSpace({ box.getMaxX(), box.getMaxY() }));
                float w = b.x - a.x, h = b.y - a.y;
                if (w > 8.f && w < m_win.width * .9f) {
                    bool circle = button && std::abs(w - h) < 6.f;
                    ledge(a.x, b.y - (text ? h * .18f : 2.f), w, button ? 7.f : 4.f, circle ? w / 2 : 0.f);
                }
                if (button) return;
            }
            for (auto child : CCArrayExt<CCNode*>(n->getChildren())) scan(child, depth + 1);
        }

        float surface(Ledge const& l, float x) const {
            if (l.round <= 0) return l.y;
            float dx = x - (l.x + l.w / 2);
            return l.y - l.round + std::sqrt(std::max(0.f, l.round * l.round - dx * dx));
        }

        void land(Ledge& l, size_t i, float amount) {
            l.h[i] = std::min(l.max, l.h[i] + amount);
            // snow slides to lower neighbours, so heaps stay soft
            for (int d : { -1, 1 }) {
                size_t j = i + d;
                if (j < l.h.size() && l.h[i] - l.h[j] > 1.2f) { l.h[i] -= .5f; l.h[j] += .5f; }
            }
        }

        void disc(float x, float y, float r, ccColor4F c) { m_pen->drawDot({ x, y }, r, c); }
        void line(CCPoint a, CCPoint b, float r, ccColor4F c) { m_pen->drawSegment(a, b, r, c); }

        void snowman(float x, float y) {
            float bob = std::sin(m_time * 1.6f);
            disc(x, y + 17, 19, SNOW);
            disc(x, y + 44, 14, SNOW);
            float hy = y + 65 + bob;
            disc(x, hy, 10.5f, SNOW);
            disc(x - 4, hy + 3, 1.5f, col(20, 20, 25));
            disc(x + 4, hy + 3, 1.5f, col(20, 20, 25));
            line({ x, hy - 1 }, { x + 11, hy - 3 }, 1.6f, col(255, 135, 30));
            line({ x - 9, y + 56 }, { x + 9, y + 56 }, 3.2f, col(205, 35, 45));
            line({ x + 6, y + 55 }, { x + 9 + bob, y + 40 }, 2.6f, col(205, 35, 45));
            line({ x - 11, hy + 8 }, { x + 11, hy + 8 }, 1.8f, col(30, 30, 36));
            line({ x, hy + 11 }, { x, hy + 17 }, 6.5f, col(30, 30, 36));
            line({ x + 13, y + 46 }, { x + 30, y + 58 + bob * 4 }, 1.2f, col(110, 70, 35));
            line({ x - 13, y + 46 }, { x - 28, y + 40 }, 1.2f, col(110, 70, 35));
            for (int i = 0; i < 3; i++) disc(x, y + 36 + i * 7, 1.7f, col(40, 40, 45));
        }

        void tree(float x, float y, bool still) {
            if (still) line({ x, y }, { x, y + 18 }, 6, col(100, 62, 32));
            for (int i = 0; i < 4; i++) {
                float base = y + 16 + i * 22, half = 42.f - i * 8;
                CCPoint p[3] = { { x - half, base }, { x + half, base }, { x, base + 36 } };
                if (still) m_pen->drawPolygon(p, 3, col(22, 105 + i * 14, 58), .8f, col(12, 70, 38));
                for (int k = 0; !still && k < 4; k++) {
                    float t = k / 3.f;
                    float lx = x - half * .8f + half * 1.6f * t, ly = base + 9 - 5 * std::sin(t * 3.14f);
                    float glow = .5f + .5f * std::sin(m_time * 4 + i * 1.7f + k * 2.1f);
                    static ccColor4F const c[4] = { col(255, 60, 60), col(255, 210, 40), col(70, 170, 255), col(255, 120, 220) };
                    auto lamp = c[(i + k) % 4];
                    disc(lx, ly, 5, { lamp.r, lamp.g, lamp.b, .28f * glow });
                    disc(lx, ly, 2.4f, lamp);
                }
            }
            if (!still) {
            float sy = y + 122, pulse = 1 + .15f * std::sin(m_time * 3);
            disc(x, sy, 9 * pulse, col(255, 225, 60, .25f));
            for (int i = 0; i < 5; i++) {
                float a = 1.5708f + i * 1.2566f;
                line({ x, sy }, { x + std::cos(a) * 7 * pulse, sy + std::sin(a) * 7 * pulse }, 1.5f, col(255, 225, 60));
            }
            return;
            }
            // stocking and present under the tree
            line({ x - 26, y + 30 }, { x - 26, y + 17 }, 4, col(205, 35, 45));
            line({ x - 26, y + 17 }, { x - 19, y + 15 }, 4, col(205, 35, 45));
            line({ x - 30, y + 31 }, { x - 22, y + 31 }, 2.5f, SNOW);
            line({ x + 22, y + 8 }, { x + 38, y + 8 }, 8, col(205, 35, 45));
            line({ x + 30, y }, { x + 30, y + 16 }, 1.8f, col(255, 215, 60));
            disc(x + 26, y + 18, 3, col(255, 215, 60));
            disc(x + 34, y + 18, 3, col(255, 215, 60));
        }

        void garland(bool still) {
            float const span = m_win.width / 6;
            static ccColor4F const c[4] = { col(255, 60, 60), col(255, 210, 40), col(70, 220, 110), col(70, 170, 255) };
            for (int s = 0; s < 6; s++) {
                CCPoint last = { s * span, m_win.height - 3 };
                for (int k = 1; k <= 12; k++) {
                    float t = k / 12.f;
                    CCPoint p = { (s + t) * span, m_win.height - 3 - 16 * std::sin(t * 3.14159f) };
                    if (still) {
                        line(last, p, 1.4f, col(30, 110, 60));
                        disc(p.x + 2, p.y - 1, 2.6f, col(35, 130, 70));
                    }
                    if (!still && k % 3 == 0 && k < 12) {
                        auto lamp = c[(s + k / 3) % 4];
                        float glow = .5f + .5f * std::sin(m_time * 3.5f + s * 2 + k);
                        disc(p.x, p.y - 5, 8, { lamp.r, lamp.g, lamp.b, .3f * glow });
                        disc(p.x, p.y - 5, 3.2f, lamp);
                    }
                    last = p;
                }
                if (!still) continue;
                // ribbon bow where two swags meet
                float bx = s * span, by = m_win.height - 6;
                CCPoint l[3] = { { bx, by }, { bx - 11, by + 6 }, { bx - 11, by - 6 } };
                CCPoint r[3] = { { bx, by }, { bx + 11, by + 6 }, { bx + 11, by - 6 } };
                m_pen->drawPolygon(l, 3, col(215, 35, 50), 0, col(215, 35, 50));
                m_pen->drawPolygon(r, 3, col(215, 35, 50), 0, col(215, 35, 50));
                line({ bx, by }, { bx - 5, by - 13 }, 1.8f, col(215, 35, 50));
                line({ bx, by }, { bx + 5, by - 13 }, 1.8f, col(215, 35, 50));
                disc(bx, by, 3, col(255, 215, 60));
            }
        }

        void moon(float x, float y) {
            for (int i = 4; i > 0; i--) disc(x, y, 13.f + i * 5, col(255, 240, 190, .05f));
            disc(x, y, 14, col(255, 244, 205));
            disc(x - 4, y + 3, 3, col(232, 218, 175));
            disc(x + 5, y - 4, 2, col(232, 218, 175));
        }

        // santa crosses the sky with three reindeer
        void sleigh() {
            float x = std::fmod(m_time * 55.f, m_win.width + 300.f) - 100.f;
            float y = m_win.height - 42 + 6 * std::sin(m_time * 2);
            auto dark = col(120, 70, 40);
            line({ x - 16, y }, { x + 4, y }, 6, col(205, 35, 45));
            line({ x - 18, y - 8 }, { x + 8, y - 8 }, 1.2f, col(255, 215, 60));
            disc(x - 7, y + 10, 4.5f, col(205, 35, 45));
            disc(x - 6, y + 15, 3, SNOW);
            for (int i = 0; i < 3; i++) {
                float rx = x + 32 + i * 28, ry = y + 3 * std::sin(m_time * 7 + i * 1.5f);
                line({ rx - 7, ry }, { rx + 5, ry }, 3.5f, dark);
                disc(rx + 9, ry + 5, 3, dark);
                line({ rx - 6, ry - 2 }, { rx - 10, ry - 9 }, 1, dark);
                line({ rx + 4, ry - 2 }, { rx + 8, ry - 9 }, 1, dark);
                line({ rx + 9, ry + 7 }, { rx + 7, ry + 13 }, .8f, dark);
                line({ rx - 17, ry }, { rx - 9, ry }, .5f, col(255, 215, 60));
                if (i == 2) disc(rx + 12, ry + 4, 1.8f, col(255, 40, 40));
            }
            for (int i = 1; i <= 14; i++) {
                float a = 1 - i / 15.f;
                disc(x - 18 - i * 6, y + 4 * std::sin(m_time * 6 + i), 2.2f * a, col(255, 225, 120, a));
            }
        }

        bool init() override {
            if (!CCNode::init()) return false;
            m_win = CCDirector::get()->getWinSize();
            m_back = CCDrawNode::create();
            m_front = CCDrawNode::create();
            m_still = CCDrawNode::create();
            m_still->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
            this->addChild(m_still, -1);
            m_pen = m_still;
            garland(true);
            tree(m_win.width - 48, 4, true);
            moon(46, m_win.height - 54);
            m_pen = m_back;
            this->addChild(m_back);
            this->addChild(m_front, 1);
            for (auto d : { m_back, m_front }) d->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
            for (int i = 0; i < 110; i++)
                m_flakes.push_back({ rnd(0, m_win.width), rnd(0, m_win.height), rnd(.8f, 2.4f), rnd(18, 45), rnd(0, 6.28f) });
            this->scheduleUpdate();
            return true;
        }

        void update(float dt) override {
            dt = std::min(dt, 1 / 30.f);
            m_time += dt;
            // wait one frame so layouts and popup animation have a size
            if (!m_scanned && m_time > .3f) {
                m_scanned = true;
                ledge(0, 0, m_win.width, 16);
                for (size_t i = 0; i < m_ledges[0].h.size(); i++)
                    m_ledges[0].h[i] = 6 + 3 * std::sin(i * .11f) + 2 * std::sin(i * .31f);
                scan(this->getParent(), 0);
            }
            m_back->clear();
            m_front->clear();
            garland(false);
            sleigh();
            snowman(42, 4);
            tree(m_win.width - 48, 4, false);
            float wind = 10 * std::sin(m_time * .35f);
            auto mouse = this->convertToNodeSpace(geode::cocos::getMousePos());
            for (auto& f : m_flakes) {
                float before = f.y;
                f.y -= f.speed * dt;
                f.x += (wind + 12 * std::sin(m_time * 1.3f + f.phase)) * dt;
                auto away = ccpSub({ f.x, f.y }, mouse);
                float dist = ccpLength(away);
                if (dist > .1f && dist < 36.f) {
                    float push = (36.f - dist) * 5.f * dt / dist;
                    f.x += away.x * push;
                    f.y += away.y * push;
                }
                bool stuck = false;
                for (auto& l : m_ledges) {
                    if (f.x < l.x || f.x >= l.x + l.w) continue;
                    size_t i = std::min(static_cast<size_t>((f.x - l.x) / STEP), l.h.size() - 1);
                    float top = surface(l, f.x) + l.h[i];
                    if (before >= top && f.y < top) { land(l, i, f.r * .45f); stuck = true; break; }
                }
                if (stuck || f.y < 0) { f.y = m_win.height + rnd(0, 30); f.x = rnd(0, m_win.width); }
                f.x = std::fmod(f.x + m_win.width, m_win.width);
                m_front->drawDot({ f.x, f.y }, f.r, col(255, 255, 255, .35f + f.r * .25f));
                // near flakes show their six arms
                if (f.r > 2.f) for (int i = 0; i < 3; i++) {
                    float a = f.phase + m_time * .8f + i * 1.0472f, dx = std::cos(a) * f.r * 2.2f, dy = std::sin(a) * f.r * 2.2f;
                    m_front->drawSegment({ f.x - dx, f.y - dy }, { f.x + dx, f.y + dy }, .35f, col(225, 240, 255, .8f));
                }
            }
            for (auto& l : m_ledges)
                for (size_t i = 0; i < l.h.size(); i++) {
                    if (l.h[i] < .4f) continue;
                    float x = std::min(l.x + i * STEP + 1.5f, l.x + l.w);
                    float base = surface(l, x);
                    m_front->drawSegment({ x, base }, { x, base + std::max(0.f, l.h[i] - 2) }, 2.2f, SNOW);
                }
        }

    public:
        static Snow* create() {
            auto ret = new Snow();
            if (ret->init()) { ret->autorelease(); return ret; }
            delete ret;
            return nullptr;
        }
    };
}

namespace moz::xmas {
    bool on() { return Mod::get()->getSavedValue<bool>("xmas", false); }
    void set(bool v) { Mod::get()->setSavedValue<bool>("xmas", v); }

    void theme() {
        bool x = on();
        bool m = !x && Mod::get()->getSavedValue<bool>("modern", false);
        ui::YELLOW = x ? ccColor3B { 226, 46, 60 } : ccColor3B { 255, 229, 0 };
        ui::DARK = x ? ccColor3B { 24, 78, 50 } : ccColor3B { 34, 34, 38 };
        ui::CARD = x ? ccColor3B { 220, 255, 230 } : ccColor3B { 255, 244, 190 };
        ui::INK = x ? ccColor3B { 255, 255, 255 } : ccColor3B { 14, 12, 2 };
        ui::GREY = x ? ccColor3B { 190, 215, 200 } : ccColor3B { 150, 148, 140 };
        if (m) {
            ui::YELLOW = { 255, 196, 36 };
            ui::DARK = { 92, 58, 12 };
            ui::CARD = { 255, 232, 160 };
            ui::GREY = { 226, 205, 150 };
        }
    }

    void backdrop(CCNode* parent, CCSize size, bool panel) {
        bool modern = panel && !on() && Mod::get()->getSavedValue<bool>("modern", false);
        if (!parent || (!on() && !panel)) return;
        if (auto sky = Sky::create(size, modern ? 2.f : on() ? (panel ? 1.f : 0.f) : 3.f)) {
            sky->setID("xmas-sky"_spr);
            parent->addChild(sky, panel ? -1 : -10);
        }
    }

    void attach(CCNode* root) {
        if (!root) return;
        theme();
        if (auto old = root->getChildByID("xmas"_spr)) old->removeFromParent();
        if (auto old = root->getChildByID("xmas-sky"_spr)) old->removeFromParent();
        if (!on()) return;
        // the pause screen gets its own aurora, the mod menu builds one inside its panel
        if (typeinfo_cast<PauseLayer*>(root)) backdrop(root, CCDirector::get()->getWinSize(), false);
        auto snow = Snow::create();
        snow->setID("xmas"_spr);
        root->addChild(snow, 200);
    }
}
