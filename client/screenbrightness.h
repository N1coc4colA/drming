#ifndef SCREENBRIGHTNESS_H
#define SCREENBRIGHTNESS_H

#include <QCoreApplication>

/**
 * Platform-neutral screen brightness interface.
 *
 * Concrete providers expose the same model and operations to QML while
 * choosing how to handle brightness per platform.
 */
class ScreenBrightness : public QObject
{
    Q_OBJECT
    Q_PROPERTY(float brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(bool available READ serviceAvailable NOTIFY availabilityChanged)

public:
    explicit ScreenBrightness(QObject *parent);
    ~ScreenBrightness() override = default;

    /// Returns the platform provider singleton, creating it on demand.
    static ScreenBrightness *instance(QObject *parent = qApp);

    /// Provides the screen's brightness, correct if the service's available.
    /// The value ranges from 0.0 to 1.0.
    float brightness() const
    {
        return m_brightness;
    }

    inline auto serviceAvailable() const
    {
        return m_available;
    }

Q_SIGNALS:
    void availabilityChanged(bool available);
    void brightnessChanged(float value);

public Q_SLOTS:
    /// Change the screen's brightness, effective if the service's available.
    /// The value ranges from 0.0 to 1.0.
    virtual void setBrightness(float value) = 0;

protected:
    /// Current brightness of the screen
    /// The value must be within [0.0, 1.0].
    float m_brightness = 0.f;

    /// Updates the exposed brightness model and notifies QML.
    void updateBrightness(float value);

    /// Change the service's availability status.
    void setAvailable(bool availability);

private:
    /// Tells if the service's available.
    bool m_available = false;

    /// Process-wide provider instance.
    static ScreenBrightness *m_instance;
};

#endif // SCREENBRIGHTNESS_H
