#ifndef BRIGHTNESSPLATFORM_H
#define BRIGHTNESSPLATFORM_H

#include <QJniObject>

#include "../../screenbrightness.h"

namespace Platform {

/// Coordinates multicast DNS service discovery.
class ScreenBrightness : public ::ScreenBrightness
{
    Q_OBJECT

public:
    explicit ScreenBrightness(QObject *parent = nullptr);

    void setBrightness(float value) override;
};

} // namespace Platform

#endif // BRIGHTNESSPLATFORM_H
