#include "ServerFinder.h"

#include <SFML/Network.hpp>
#include <SFML/System.hpp>

#include <fstream>

namespace
{
    const char savedFileName[] = "online_server.txt";
    const char publicServer[] = "thadav.com";
    const char question[] = "{\"jsonClass\": \"FrontendMessage$GetRooms\"}";

    // The address that the first list of rooms came from.
    std::string ask(const sf::IpAddress& to, unsigned short port, int milliseconds)
    {
        if(to == sf::IpAddress::None)
            return "";

        sf::UdpSocket socket;
        socket.setBlocking(false);
        if(socket.bind(sf::Socket::AnyPort) != sf::Socket::Done)
            return "";

        std::vector<char> answer(sf::UdpSocket::MaxDatagramSize);
        sf::Clock clock;
        int sent = 0;
        while(clock.getElapsedTime().asMilliseconds() < milliseconds)
        {
            // Again now and then, one can get lost.
            if(clock.getElapsedTime().asMilliseconds() >= sent * 250)
            {
                socket.send(question, sizeof(question) - 1, to, port);
                ++sent;
            }

            size_t received = 0;
            sf::IpAddress from;
            unsigned short fromPort = 0;
            if(socket.receive(&answer[0], answer.size(), received, from, fromPort) == sf::Socket::Done && received > 0 && answer[0] == '[')
                return from.toString();

            sf::sleep(sf::milliseconds(10));
        }
        return "";
    }
}

std::string ServerFinder::findOnLAN(unsigned short port, int milliseconds)
{
    return ask(sf::IpAddress::Broadcast, port, milliseconds);
}

bool ServerFinder::isThere(const std::string& address, unsigned short port, int milliseconds)
{
    return !address.empty() && !ask(sf::IpAddress(address), port, milliseconds).empty();
}

std::string ServerFinder::getSaved()
{
    std::string address;
    std::ifstream file(savedFileName);
    file >> address;
    return address;
}

void ServerFinder::save(const std::string& address)
{
    if(address != getSaved())
        std::ofstream(savedFileName) << address << std::endl;
}

std::string ServerFinder::find(unsigned short port)
{
    const std::string saved = getSaved();
    if(isThere(saved, port, 700))
        return saved;

    const std::string home = findOnLAN(port, 700);
    if(!home.empty())
        return home;
    return saved.empty() || isThere(publicServer, port, 1500) ? publicServer : saved;
}
