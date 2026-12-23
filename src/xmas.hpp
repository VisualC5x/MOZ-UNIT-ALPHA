#pragma once
#include <Geode/Geode.hpp>

namespace moz::xmas {
    bool on();
    void set(bool v);
    void theme();                                 // recolor the menu kit
    void backdrop(cocos2d::CCNode* parent, cocos2d::CCSize size, bool panel);  // shader layer
    void attach(cocos2d::CCNode* root);           // add or remove the decorations
}
