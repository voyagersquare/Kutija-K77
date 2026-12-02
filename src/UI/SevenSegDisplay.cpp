#include "SevenSegDisplay.h"
#include <cmath>

namespace k77 {

// Bit order: bit0=a(top), bit1=b(tr), bit2=c(br), bit3=d(bot), bit4=e(bl), bit5=f(tl), bit6=g(mid)
uint8_t SevenSegDisplay::charToSegments(char c) {
    switch (c) {
        case '0': return 0b0111111;
        case '1': return 0b0000110;
        case '2': return 0b1011011;
        case '3': return 0b1001111;
        case '4': return 0b1100110;
        case '5': return 0b1101101;
        case '6': return 0b1111101;
        case '7': return 0b0000111;
        case '8': return 0b1111111;
        case '9': return 0b1101111;
        case '-': return 0b1000000;
        case 'A': case 'a': return 0b1110111;
        case 'B': case 'b': return 0b1111100;
        case 'C': return 0b0111001;
        case 'c': return 0b1011000;
        case 'D': case 'd': return 0b1011110;
        case 'E': case 'e': return 0b1111001;
        case 'F': case 'f': return 0b1110001;
        case 'G': case 'g': return 0b0111101;
        case 'H': return 0b1110110;
        case 'h': return 0b1110100;
        case 'I': case 'i': return 0b0000110;
        case 'L': case 'l': return 0b0111000;
        case 'M': case 'm': case 'N': case 'n': return 0b1010100;
        case 'O': return 0b0111111;
        case 'o': return 0b1011100;
        case 'P': case 'p': return 0b1110011;
        case 'Q': case 'q': return 0b1100111;
        case 'R': case 'r': return 0b1010000;
        case 'S': case 's': return 0b1101101;
        case 'T': case 't': return 0b1111000;
        case 'U': return 0b0111110;
        case 'u': case 'v': case 'V': return 0b0011100;
        case 'Y': case 'y': return 0b1101110;
        case '?': return 0b1010011;
        default:  return 0;
    }
}

void SevenSegDisplay::drawDigit(juce::Graphics& g, float cx, float cy, float h, uint8_t mask) {
    const float w     = h * 0.50f;
    const float t     = h * 0.115f;
    const float slant = 0.14f;
    const float hw    = w * 0.5f;
    const float hh    = h * 0.5f;
    const float gap   = t * 0.22f;

    auto pt = [&](float x, float y) -> juce::Point<float> {
        return {cx + x - y * slant, cy + y};
    };

    auto makePoly = [&](std::initializer_list<std::pair<float, float>> coords) {
        juce::Path p;
        bool first = true;
        for (auto [x, y] : coords) {
            auto q = pt(x, y);
            if (first) { p.startNewSubPath(q); first = false; }
            else p.lineTo(q);
        }
        p.closeSubPath();
        return p;
    };

    juce::Path segs[7] = {
        // a (top)
        makePoly({{-hw+gap+t*0.4f, -hh}, {hw-gap-t*0.4f, -hh}, {hw-gap-t*0.8f, -hh+t}, {-hw+gap+t*0.8f, -hh+t}}),
        // b (top-right)
        makePoly({{hw-t, -hh+gap+t*0.8f}, {hw, -hh+gap+t*0.3f}, {hw, -gap-t*0.1f}, {hw-t, -gap-t*0.4f}}),
        // c (bottom-right)
        makePoly({{hw-t, gap+t*0.4f}, {hw, gap+t*0.1f}, {hw, hh-gap-t*0.3f}, {hw-t, hh-gap-t*0.8f}}),
        // d (bottom)
        makePoly({{-hw+gap+t*0.8f, hh-t}, {hw-gap-t*0.8f, hh-t}, {hw-gap-t*0.4f, hh}, {-hw+gap+t*0.4f, hh}}),
        // e (bottom-left)
        makePoly({{-hw, gap+t*0.1f}, {-hw+t, gap+t*0.4f}, {-hw+t, hh-gap-t*0.8f}, {-hw, hh-gap-t*0.3f}}),
        // f (top-left)
        makePoly({{-hw, -hh+gap+t*0.3f}, {-hw+t, -hh+gap+t*0.8f}, {-hw+t, -gap-t*0.4f}, {-hw, -gap-t*0.1f}}),
        // g (middle)
        makePoly({{-hw+gap+t*0.5f, -t*0.5f}, {hw-gap-t*0.5f, -t*0.5f}, {hw-gap-t*0.1f, 0.0f},
                  {hw-gap-t*0.5f, t*0.5f}, {-hw+gap+t*0.5f, t*0.5f}, {-hw+gap+t*0.1f, 0.0f}})
    };

    const juce::Colour dimCol  = juce::Colour::fromRGB(36, 9, 14);
    const juce::Colour glowCol = juce::Colour::fromRGBA(255, 24, 64, 58);
    const juce::Colour litCol  = juce::Colour::fromRGB(255, 36, 78);
    const juce::Colour coreCol = juce::Colour::fromRGBA(255, 210, 220, 150);

    for (int i = 0; i < 7; ++i) {
        const bool lit = (mask & (1u << i)) != 0;
        if (!lit) {
            g.setColour(dimCol);
            g.fillPath(segs[i]);
        } else {
            g.setColour(glowCol);
            g.strokePath(segs[i], juce::PathStrokeType(t * 0.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(litCol);
            g.fillPath(segs[i]);
            g.setColour(coreCol);
            g.strokePath(segs[i], juce::PathStrokeType(t * 0.18f));
        }
    }
}

void SevenSegDisplay::draw(juce::Graphics& g, juce::Rectangle<float> bounds, const std::string& text6) {
    // Dark smoked acrylic backing
    g.setColour(juce::Colour::fromRGB(9, 3, 5));
    g.fillRoundedRectangle(bounds, 4.0f);

    const float marginX = bounds.getWidth() * 0.095f;
    const float stepX   = (bounds.getWidth() - 2.0f * marginX) / 5.0f;
    const float cy      = bounds.getCentreY();
    const float digitH  = bounds.getHeight() * 0.72f;

    std::string padded = text6;
    padded.resize(6, ' ');

    for (int i = 0; i < 6; ++i) {
        const float cx = bounds.getX() + marginX + i * stepX;
        drawDigit(g, cx, cy, digitH, charToSegments(padded[static_cast<size_t>(i)]));
    }

    // Subtle smoked glass sheen across top third
    juce::ColourGradient sheen(juce::Colour::fromRGBA(255, 255, 255, 16), bounds.getX(), bounds.getY(),
                               juce::Colour::fromRGBA(255, 255, 255, 0), bounds.getX(), bounds.getY() + bounds.getHeight() * 0.42f,
                               false);
    g.setGradientFill(sheen);
    g.fillRoundedRectangle(bounds.reduced(1.0f), 3.0f);
}

} // namespace k77
