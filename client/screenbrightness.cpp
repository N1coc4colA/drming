#include "screenbrightness.h"

#ifdef Q_OS_ANDROID
#include "platform/android/screenbrightness.h"
#else
#include "platform/linux/screenbrightness.h"
#endif

ScreenBrightness *ScreenBrightness::m_instance = nullptr;

ScreenBrightness *ScreenBrightness::instance(QObject *parent)
{
    if (!m_instance) {
        m_instance = new Platform::ScreenBrightness(parent);
    }

    return m_instance;
}

ScreenBrightness::ScreenBrightness(QObject *parent)
    : QObject(parent)
{}

void ScreenBrightness::setAvailable(bool availability)
{
    if (m_available == availability) {
        return;
    }

    m_available = availability;
    Q_EMIT availabilityChanged(availability);
}

void ScreenBrightness::updateBrightness(float value)
{
    if (value < 0.f) {
        value = 0.f;
    } else if (value > 1.f) {
        value = 1.f;
    }

    if (m_brightness == value) {
        return;
    }

    m_brightness = value;
    Q_EMIT brightnessChanged(value);
}
