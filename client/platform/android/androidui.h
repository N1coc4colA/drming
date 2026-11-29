#ifndef ANDROIDUIPLATFORM_H
#define ANDROIDUIPLATFORM_H

#include <QCoreApplication>
#include <QJniObject>

namespace Platform {

/// Bridges Qt UI calls to the Android activity.
class AndroidUi : public QObject
{
    Q_OBJECT

public:
    explicit AndroidUi(QObject *parent = nullptr);

    /// Hides system UI and enters immersive full-screen mode.
    Q_INVOKABLE void enterFullScreen();
    /// Restores the system UI after immersive mode.
    Q_INVOKABLE void leaveFullScreen();

    void setBrightness(float value);
    float brightness() const;
    void notifyBrightnessChanged(float value);

    static AndroidUi *instance()
    {
        if (!m_instance) {
            m_instance = new AndroidUi(qApp);
        }

        return m_instance;
    }

Q_SIGNALS:
    void brightnessChanged(float brightness);

private:
    /// JNI wrapper for the AndroidUi Java helper.
    QJniObject m_javaHelper{};

    static AndroidUi *m_instance;
};

} // namespace Platform

#endif // ANDROIDUIPLATFORM_H
