#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <string>

namespace k77 {

class SevenSegDisplay {
public:
    static void draw(juce::Graphics& g,
                     juce::Rectangle<float> bounds,
                     const std::string& text6);

private:
    static uint8_t charToSegments(char c);
    static void drawDigit(juce::Graphics& g,
                          float cx, float cy, float h,
                          uint8_t mask);
};

} // namespace k77
