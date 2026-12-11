#include "PinnedApp.hpp"
#include <cassert>
#include <memory>
#include <string>

int main()
{
	bool installed = true;
	int searches = 0;
	auto exact = [&](const char* id) -> std::shared_ptr<int> {
		return installed && std::string(id) == "chrome-example-Default.desktop"
			? std::make_shared<int>(1) : nullptr;
	};
	auto search = [&](std::string) { ++searches; return std::make_shared<int>(2); };
	const std::string pin = "chrome-example-Default";
	assert(*PinnedApp::resolve(pin, exact, search) == 1);
	installed = false;
	assert(!PinnedApp::resolve(pin, exact, search));
	assert(searches == 0);
	installed = true;
	assert(*PinnedApp::resolve(pin, exact, search) == 1);
	assert(*PinnedApp::resolve("other-app", exact, search) == 2);
	assert(searches == 1);
}
