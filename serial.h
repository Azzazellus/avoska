#pragma once
#include <string>
#include <vector>

class SerialPort
{
public:
    SerialPort();
    ~SerialPort();

    bool open(const std::string& port, int baudrate);
    void close();
    bool isOpen() const;

    bool write(const std::string& data);
    bool readLine(std::string& out);

    static std::vector<std::string> listPorts();

private:
    void* handle;
};
