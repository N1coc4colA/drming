#include "androidui.h"

#include "native.h"

namespace Platform {

AndroidUi *AndroidUi::m_instance = nullptr;

AndroidUi::AndroidUi(QObject *parent)
    : QObject(parent)
{
    if (!createNativeObject_AndroidUi(m_javaHelper)) {
        return; // [TODO] Generate an exception
    }
}

void AndroidUi::enterFullScreen()
{
    m_javaHelper.callMethod<void>("enterFullScreen");
}

void AndroidUi::leaveFullScreen()
{
    m_javaHelper.callMethod<void>("leaveFullScreen");
}

void AndroidUi::setBrightness(const float value)
{
    m_javaHelper.callMethod<void>("setBrightness", static_cast<jfloat>(value));
}

float AndroidUi::brightness() const
{
    return m_javaHelper.callMethod<jfloat>("getBrightness");
}

void AndroidUi::notifyBrightnessChanged(const float value)
{
    Q_EMIT brightnessChanged(value);
}

} // namespace Platform
