#pragma once
#include <Geode/Geode.hpp>
using namespace geode::prelude;

// small widget kit: black and banana yellow, round buttons
namespace moz::ui {
    inline constexpr ccColor3B YELLOW { 255, 229, 0 };
    inline constexpr ccColor3B DARK { 34, 34, 38 };
    inline constexpr ccColor3B CARD { 255, 244, 190 };
    inline constexpr ccColor3B INK { 14, 12, 2 };
    inline constexpr ccColor3B GREY { 150, 148, 140 };

    inline CCLabelBMFont* text(std::string const& t, float scale, ccColor3B color = ccWHITE) {
        auto l = CCLabelBMFont::create(t.c_str(), "ui.fnt"_spr);
        l->setScale(scale);
        l->setColor(color);
        return l;
    }
    // shrink a label until it fits
    inline CCLabelBMFont* fit(CCLabelBMFont* l, float width) {
        float w = l->getContentSize().width * l->getScale();
        if (w > width) l->setScale(l->getScale() * width / w);
        return l;
    }
    inline CCNode* put(CCNode* parent, CCNode* child, float x, float y, float ax = .5f) {
        child->setAnchorPoint({ ax, .5f });
        child->setPosition({ x, y });
        parent->addChild(child);
        return child;
    }
    inline CCScale9Sprite* box(char const* file, float w, float h, ccColor3B color, GLubyte alpha) {
        auto s = CCScale9Sprite::create(file);
        s->setContentSize({ w, h });
        s->setColor(color);
        s->setOpacity(alpha);
        return s;
    }
    inline CCScale9Sprite* card(float w, float h, GLubyte alpha = 16, ccColor3B color = CARD) {
        return box("card.png"_spr, w, h, color, alpha);
    }
    inline CCScale9Sprite* pill(float w, float h, ccColor3B color = DARK, GLubyte alpha = 255) {
        return box("pill.png"_spr, w, h, color, alpha);
    }
    inline CCSprite* icon(char const* file, float size, ccColor3B color) {
        auto s = CCSprite::create(file);
        s->setScale(size / s->getContentSize().width);
        s->setColor(color);
        return s;
    }
    inline CCNode* roundFace(char const* file, float size, ccColor3B back, ccColor3B front) {
        auto face = CCNode::create();
        face->setContentSize({ size, size });
        auto shadow = icon("glow.png"_spr, size * 1.6f, ccBLACK);
        shadow->setOpacity(130);
        put(face, shadow, size / 2, size / 2 - 1.5f);
        auto circle = icon("circle.png"_spr, size, back);
        circle->setID("back"_spr);
        put(face, circle, size / 2, size / 2);
        auto ring = icon("ring.png"_spr, size, YELLOW);
        ring->setOpacity(70);
        put(face, ring, size / 2, size / 2);
        put(face, icon(file, size * .48f, front), size / 2, size / 2);
        return face;
    }
    inline CCMenuItemSpriteExtra* item(CCNode* face, std::function<void()> fn) {
        auto b = CCMenuItemExt::createSpriteExtra(face, [fn](auto) { fn(); });
        b->m_scaleMultiplier = 1.08f;
        return b;
    }

    // reports press and release, for hold-to-step
    class HoldButton : public CCMenuItemSprite {
        std::function<void(bool)> m_fn;
    public:
        static HoldButton* create(CCNode* face, std::function<void(bool)> fn) {
            auto ret = new HoldButton();
            auto holder = CCSprite::create();
            holder->setContentSize(face->getContentSize());
            face->setPosition({ 0.f, 0.f });
            holder->addChild(face);
            if (ret->initWithNormalSprite(holder, nullptr, nullptr, nullptr, nullptr)) {
                ret->m_fn = std::move(fn);
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }
        void selected() override {
            CCMenuItemSprite::selected();
            this->setScale(1.12f);
            m_fn(true);
        }
        void unselected() override {
            CCMenuItemSprite::unselected();
            this->setScale(1.f);
            m_fn(false);
        }
        void activate() override {}
        void onExit() override {
            m_fn(false);
            CCMenuItemSprite::onExit();
        }
    };
}
