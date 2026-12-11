#pragma once

#include <string>

namespace PinnedApp
{
	// A Chrome app pin identifies one specific launcher, not a search term.
	// Keep the setting on a redraw so a temporarily removed launcher can return.
	template<typename Exact, typename Search>
	auto resolve(const std::string& id, Exact exact, Search search) -> decltype(exact(""))
	{
		auto info = exact((id + ".desktop").c_str());
		if (info || id.compare(0, 7, "chrome-") == 0) return info;
		return search(id);
	}
}
