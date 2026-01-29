#include "serial.h"
#include <windows.h>
#include <sstream>

SerialPort::SerialPort() : handle(nullptr) {}
SerialPort::~SerialPort() { close(); }

bool SerialPort::open(const std::string& port, int baudrate)
{
    close();

    std::string full = "\\\\.\\" + port;
    handle = CreateFileA(
        full.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );

    if (handle == INVALID_HANDLE_VALUE)
    {
        handle = nullptr;
        return false;
    }

    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    GetCommState(handle, &dcb);

    dcb.BaudRate = baudrate;
    dcb.ByteSize = 8;
    dcb.StopBits = ONESTOPBIT;
    dcb.Parity   = NOPARITY;

    SetCommState(handle, &dcb);

    COMMTIMEOUTS t{};
    t.ReadIntervalTimeout = 50;
    t.ReadTotalTimeoutConstant = 50;
    t.ReadTotalTimeoutMultiplier = 10;
    SetCommTimeouts(handle, &t);

    return true;
}

void SerialPort::close()
{
    if (handle)
    {
        CloseHandle(handle);
        handle = nullptr;
    }
}

bool SerialPort::isOpen() const
{
    return handle != nullptr;
}

bool SerialPort::write(const std::string& data)
{
    if (!handle) return false;
    DWORD written;
    return WriteFile(handle, data.c_str(), data.size(), &written, nullptr);
}

bool SerialPort::readLine(std::string& out)
{
    out.clear();
    if (!handle) return false;

    char c;
    DWORD read;
    while (true)
    {
        if (!ReadFile(handle, &c, 1, &read, nullptr) || read == 0)
            return false;

        if (c == '\n') return true;
        if (c != '\r') out += c;
    }
/*123*/
}

std::vector<std::string> SerialPort::listPorts()
{
    std::vector<std::string> ports;
    for (int i = 1; i <= 32; i++)
        ports.push_back("COM" + std::to_string(i));
    return ports;
}
