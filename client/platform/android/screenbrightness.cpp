#include "screenbrightness.h"

#include "androidui.h"

namespace Platform {

ScreenBrightness::ScreenBrightness(QObject *parent)
    : ::ScreenBrightness(parent)
{
    setAvailable(true);

    AndroidUi *ui = AndroidUi::instance();
    updateBrightness(ui->brightness());

    connect(ui, &AndroidUi::brightnessChanged, this, [this](const float value) {
        updateBrightness(value);
    });
}

void ScreenBrightness::setBrightness(const float value)
{
    float clamped = value;
    if (clamped < 0.f) {
        clamped = 0.f;
    } else if (clamped > 1.f) {
        clamped = 1.f;
    }

    AndroidUi::instance()->setBrightness(clamped);
    updateBrightness(clamped);
}

} // namespace Platform
