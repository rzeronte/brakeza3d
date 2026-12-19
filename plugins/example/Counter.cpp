// Ejemplo de plugin: una clase C++ propia usable desde Lua, sin tocar el motor.
//   powershell plugins/build_plugin.ps1 plugins/example/Counter.cpp
// En Lua:  local c = Counter.new(5); c:add(3); print(c:get())   --> 8
#include "../../include/LUA/BrakezaPlugin.h"

class Counter {
public:
    Counter() = default;
    explicit Counter(int start) : value(start) {}
    void add(int n) { value += n; }
    int get() const { return value; }
    int value = 0;
};

BZ_PLUGIN_INFO("Counter", "1.0", "Brakeza3D", "Example plugin: a C++ counter class usable from Lua");

BZ_PLUGIN(lua)
{
    lua.new_usertype<Counter>(
        "Counter",
        sol::constructors<Counter(), Counter(int)>(),
        "value", &Counter::value,
        "add", &Counter::add,
        "get", &Counter::get
    );
}
