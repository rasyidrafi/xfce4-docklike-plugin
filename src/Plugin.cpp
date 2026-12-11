/*
 * Copyright (c) 2019-2020 Nicolas Szabo <nszabo@vivaldi.net>
 * Copyright (c) 2020-2021 David Keogh <davidtkeogh@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "Plugin.hpp"

#ifdef HAVE_XFCE_REVISION_H
#include "xfce-revision.h"
#endif

static void handlePinCall(GDBusConnection*, const gchar*, const gchar*, const gchar*,
	const gchar* method, GVariant* args, GDBusMethodInvocation* invocation, gpointer data)
{
	const char* id;
	gboolean desired = FALSE;
	bool write = g_str_equal(method, "SetPinned");
	if (write) g_variant_get(args, "(&sb)", &id, &desired);
	else g_variant_get(args, "(&s)", &id);
	auto plugin = static_cast<Plugin*>(data);
	auto app = plugin->mAppInfos->byDesktopId(id);
	if (!app)
	{
		g_dbus_method_invocation_return_error(invocation, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Unknown desktop ID: %s", id);
		return;
	}
	if (write) plugin->mDock->setAppPinned(app, desired);
	g_dbus_method_invocation_return_value(invocation, g_variant_new("(b)", plugin->mDock->pinnedGroup(app) != nullptr));
}


void Plugin::exportPins()
{
	// Each instance exports the same object path under its own well-known name.
	GError* error = nullptr;
	gchar* address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, &error);
	if (address)
	{
		mPinBus = g_dbus_connection_new_for_address_sync(address,
			GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
			nullptr, nullptr, &error);
		g_free(address);
	}
	if (mPinBus)
	{
		g_dbus_connection_set_exit_on_close(mPinBus, false);
		static const GDBusInterfaceVTable handlers = {handlePinCall, nullptr, nullptr, {nullptr}};
		GDBusNodeInfo* api = g_dbus_node_info_new_for_xml("<node><interface name='org.xfce.Docklike.Pins1'>"
			"<method name='IsPinned'><arg type='s' direction='in'/><arg type='b' direction='out'/></method>"
			"<method name='SetPinned'><arg type='s' direction='in'/><arg type='b' direction='in'/><arg type='b' direction='out'/></method>"
			"</interface></node>", nullptr);
		mPinRegistration = g_dbus_connection_register_object(mPinBus, "/org/xfce/Docklike/Pins", api->interfaces[0],
			&handlers, this, nullptr, &error);
		g_dbus_node_info_unref(api);
		if (mPinRegistration)
		{
			auto name = "org.xfce.Docklike.Pins1.Instance" + std::to_string(xfce_panel_plugin_get_unique_id(mXfPlugin));
			mPinName = g_bus_own_name_on_connection(mPinBus, name.c_str(), G_BUS_NAME_OWNER_FLAGS_NONE, nullptr, nullptr, nullptr, nullptr);
		}
	}
	if (error)
	{
		g_warning("Could not export Docklike pins: %s", error->message);
		g_error_free(error);
	}
}

Plugin::Plugin(XfcePanelPlugin* xfPlugin) : mXfPlugin(xfPlugin)
{
	xfce_textdomain(GETTEXT_PACKAGE, PACKAGE_LOCALE_DIR, nullptr);

	mSettings = new Settings(this);
	mAppInfos = new AppInfos(this);
	mXfw = new Xfw(this);
	mDock = new Dock(this);
	mLauncherEntry = new LauncherEntry(this);
	mTheme = new Theme(this);
	mHotkeys = new Hotkeys(this);
	mSettingsDialog = new SettingsDialog(this);

	mInitialized = true;
	mDock->drawGroups();
	exportPins();

	gtk_container_add(GTK_CONTAINER(xfPlugin), mDock->mBox);
	xfce_panel_plugin_menu_show_configure(xfPlugin);
	xfce_panel_plugin_menu_show_about(xfPlugin);

	g_signal_connect(G_OBJECT(GTK_WIDGET(xfPlugin)), "size-changed",
		G_CALLBACK(+[](XfcePanelPlugin* _xfPlugin, gint size, Plugin* plugin) -> gboolean {
			plugin->mDock->onPanelResize(size);
			return true;
		}),
		this);

	g_signal_connect(G_OBJECT(GTK_WIDGET(xfPlugin)), "orientation-changed",
		G_CALLBACK(+[](XfcePanelPlugin* _xfPlugin, GtkOrientation orientation, Plugin* plugin) {
			plugin->mDock->onPanelOrientationChange(orientation);
		}),
		this);

	g_signal_connect(G_OBJECT(xfPlugin), "configure-plugin",
		G_CALLBACK(+[](XfcePanelPlugin* _xfPlugin, Plugin* plugin) {
			plugin->mSettingsDialog->popup();
		}),
		this);

	// cppcheck doesn't want this in G_CALLBACK() as long as LIBXFCE4PANEL_CHECK_VERSION is used
	auto aboutDialog = +[](XfcePanelPlugin* _xfPlugin) {
		const gchar* AUTHORS[] = {
			"Nicolas Szabo <nszabo@vivaldi.net>",
			"David Keogh <davidtkeogh@gmail.com>",
			nullptr};

#if LIBXFCE4PANEL_CHECK_VERSION(4, 21, 4)
		xfce_panel_gtk_show_about_dialog(
#else
		gtk_show_about_dialog(nullptr,
#endif
			"program-name", PACKAGE_NAME,
			"logo-icon-name", "preferences-system",
			"version", VERSION_FULL,
			"copyright", "Copyright \302\251 2019-" COPYRIGHT_YEAR " The Xfce development team",
			"license-type", GTK_LICENSE_GPL_3_0,
			"website", PACKAGE_URL,
			"authors", AUTHORS,
			"translator-credits", _("translator-credits"),
			nullptr);
	};
	g_signal_connect(G_OBJECT(xfPlugin), "about",
		G_CALLBACK(aboutDialog),
		nullptr);

	g_signal_connect(G_OBJECT(xfPlugin), "remote-event",
		G_CALLBACK(+[](XfcePanelPlugin* _xfPlugin, gchar* name, GValue* value, Plugin* plugin) -> gboolean {
			if (g_strcmp0(name, "settings") == 0)
				plugin->mSettingsDialog->popup();
			else if (g_strcmp0(name, "about") == 0)
				g_signal_emit_by_name(_xfPlugin, "about");
			else if (g_strcmp0(name, "switch-to-last-window") == 0 && plugin->mSettings->keyAloneActive)
				plugin->mXfw->switchToLastWindow();
			else if (g_strcmp0(name, "pin") == 0 || g_strcmp0(name, "unpin") == 0)
			{
				auto app = plugin->mAppInfos->byDesktopId(value && G_VALUE_HOLDS_STRING(value) ? g_value_get_string(value) : nullptr);
				if (!app) return false;
				plugin->mDock->setAppPinned(app, g_str_equal(name, "pin"));
			}
			else if (g_strcmp0(name, "activate-group") == 0)
			{
				if (G_VALUE_HOLDS_INT64(value) && plugin->mSettings->keyComboActive)
					plugin->mDock->activateGroup(g_value_get_int64(value));
				else if (G_VALUE_HOLDS_STRING(value))
					plugin->mDock->activateGroup(g_value_get_string(value));
			}
			// stop signal emission to other plugins
			return true;
		}),
		this);

	g_signal_connect(G_OBJECT(xfPlugin), "free-data",
		G_CALLBACK(+[](XfcePanelPlugin* _xfPlugin, Plugin* plugin) {
			delete plugin;
		}),
		this);

	g_signal_connect(G_OBJECT(xfPlugin), "removed",
		G_CALLBACK(+[](XfcePanelPlugin* _xfPlugin, Plugin* plugin) {
			plugin->mHotkeys->resetShortcuts();
		}),
		this);
}

Plugin::~Plugin()
{
	mInitialized = false;
	if (mPinName) g_bus_unown_name(mPinName);
	if (mPinRegistration) g_dbus_connection_unregister_object(mPinBus, mPinRegistration);
	g_clear_object(&mPinBus);
	delete mSettingsDialog;
	delete mLauncherEntry;
	delete mXfw;
	delete mDock;
	delete mAppInfos;
	delete mTheme;
	delete mHotkeys;
	delete mSettings;
}

extern "C" void construct(XfcePanelPlugin* xfPlugin) { new Plugin(xfPlugin); }
