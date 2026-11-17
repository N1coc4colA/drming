#include "application.h"

#include "../net/udp.h"

QStringList Application::getAvailableInterfaces()
{
    return UdpStreamSocket::interfaces();
}

void Application::dumpMeasures()
{
    qDebug().noquote() << ctrack::result_as_string();
}
