#pragma once

namespace MqttHandler
{

    void begin();
    void loop();
    void requestReconnect();
    bool isConnected();

} // namespace MqttHandler
