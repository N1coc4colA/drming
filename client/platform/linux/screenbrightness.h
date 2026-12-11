#ifndef BRIGHTNESSPLATFORM_H
#define BRIGHTNESSPLATFORM_H

#include "../../screenbrightness.h"

namespace Platform {

/// Coordinates multicast DNS service discovery.
class ScreenBrightness : public ::ScreenBrightness
{
    Q_OBJECT

public:
    explicit ScreenBrightness(QObject *parent = nullptr)
        : ::ScreenBrightness(parent)
    {
        setAvailable(false);
    }

    void setBrightness(float) override
    {}
};

} // namespace Platform

#endif // BRIGHTNESSPLATFORM_H
