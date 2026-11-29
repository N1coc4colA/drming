#include "application.h"

#include "../net/udp.h"

QStringList Application::getAvailableInterfaces()
{
    return UdpStreamSocket::interfaces();
}

QString Application::getPlatformName()
{
#ifdef Q_OS_ANDROID
    return QStringLiteral("android");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#elif defined(Q_OS_IOS)
    return QStringLiteral("ios");
#else
    return QStringLiteral("unknown");
#endif
}

void Application::dumpMeasures()
{
    qDebug().noquote() << ctrack::result_as_string();
}
