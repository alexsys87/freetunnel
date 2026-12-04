package org.freetunnel.android;

import android.annotation.SuppressLint;
import android.app.ActivityManager;
import android.content.ActivityNotFoundException;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.PowerManager;
import android.provider.Settings;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

/**
 * Settings > Background work: what keeps Android, and the manufacturer's own battery manager, from putting the VPN to sleep
 * while the app is not on the screen.
 *
 *  - Battery optimization. Android's Doze and App Standby may stop the service's timers and its network between maintenance
 *    windows, and some firmwares stop a foreground service outright; an app Android does not optimize is left alone.
 *  - Background restriction (Android 9 and later), which the user can set for an app and which stops its background work.
 *  - The manufacturer's own screens (autostart, protected or sleeping apps), which stock Android has no counterpart of and
 *    which kill apps on many phones whatever Android's own settings say. Only the screens of the device's manufacturer are
 *    tried, each at most once; the app's own page in Android's settings is the last resort, where Android 12 and later has
 *    "Battery: Unrestricted".
 *  - Keep awake ({@link #PREF_KEEP_AWAKE}): the VPN service holds a partial wake lock, and before Android 14 a Wi-Fi lock,
 *    while a session runs, so that the core's keepalives and the service's reconnects run while the screen is off.
 */
final class BackgroundWork {
    private BackgroundWork() { }

    /** Preference: hold the CPU (and Wi-Fi) awake while a session runs. Off by default, since it costs battery. */
    static final String PREF_KEEP_AWAKE = "keep_awake";

    /** Whether Android leaves this app out of battery optimization (always true before Android 6, which has none). */
    static boolean ignoringBatteryOptimizations(Context context) {
        PowerManager power = context.getSystemService(PowerManager.class);
        return power == null || power.isIgnoringBatteryOptimizations(context.getPackageName());
    }

    /** Whether the user restricted this app's background activity (Android 9 and later). */
    static boolean backgroundRestricted(Context context) {
        if (Build.VERSION.SDK_INT < 28) return false;
        ActivityManager activities = context.getSystemService(ActivityManager.class);
        return activities != null && activities.isBackgroundRestricted();
    }

    /**
     * Asks Android to leave this app out of battery optimization: its own question where it has one, its list of apps where it
     * does not. False when the device has neither (most TVs).
     */
    // The app is a VPN, which Android's policy names among the apps that may ask: its core holds a connection open.
    @SuppressLint("BatteryLife")
    static boolean requestIgnoreBatteryOptimizations(Context context) {
        Intent ask = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:" + context.getPackageName()));
        if (start(context, ask)) return true;
        return start(context, new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
    }

    /**
     * Opens the manufacturer's screen for apps that may run in the background, where the device has one this app knows of, and
     * otherwise the app's own page in Android's settings. False when not even that can be opened.
     */
    static boolean openManufacturerSettings(Context context) {
        for (Intent intent : manufacturerIntents(Build.MANUFACTURER, context.getPackageName())) {
            if (start(context, intent)) return true;
        }
        return openAppDetails(context);
    }

    /** The app's own page in Android's settings: Battery is on it (Android 12 and later: Unrestricted). */
    static boolean openAppDetails(Context context) {
        return start(context, new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + context.getPackageName())));
    }

    /** The prefix of an entry of {@link #manufacturerScreens} that is an intent action, not a component. */
    static final String ACTION = "action:";

    /**
     * The screens a manufacturer's firmware keeps its own list of apps allowed to start or run in the background on, best first,
     * for the device's manufacturer only (Build.MANUFACTURER, in any case): none for stock Android and for a maker not listed.
     * Each is a component, "package/class", or an intent action after {@link #ACTION}. The activities are not exported on every
     * version of a firmware, which start() takes in its stride.
     */
    static List<String> manufacturerScreens(String manufacturer) {
        String maker = manufacturer == null ? "" : manufacturer.trim().toLowerCase(Locale.ROOT);
        switch (maker) {
            case "xiaomi": case "redmi": case "poco":
                return Arrays.asList(
                        "com.miui.securitycenter/com.miui.permcenter.autostart.AutoStartManagementActivity",
                        "com.miui.powerkeeper/com.miui.powerkeeper.ui.HiddenAppsConfigActivity");
            case "huawei":
                return Arrays.asList(
                        "com.huawei.systemmanager/com.huawei.systemmanager.startupmgr.ui.StartupNormalAppListActivity",
                        "com.huawei.systemmanager/com.huawei.systemmanager.appcontrol.activity.StartupAppControlActivity",
                        "com.huawei.systemmanager/com.huawei.systemmanager.optimize.process.ProtectActivity");
            case "honor":
                return Arrays.asList(
                        "com.hihonor.systemmanager/com.hihonor.systemmanager.startupmgr.ui.StartupNormalAppListActivity",
                        "com.huawei.systemmanager/com.huawei.systemmanager.startupmgr.ui.StartupNormalAppListActivity");
            case "oppo": case "realme": case "oneplus":
                return Arrays.asList(
                        "com.coloros.safecenter/com.coloros.safecenter.permission.startup.StartupAppListActivity",
                        "com.coloros.safecenter/com.coloros.safecenter.startupapp.StartupAppListActivity",
                        "com.oppo.safe/com.oppo.safe.permission.startup.StartupAppListActivity",
                        "com.oneplus.security/com.oneplus.security.chainlaunch.view.ChainLaunchAppListActivity");
            case "vivo": case "iqoo":
                return Arrays.asList(
                        "com.vivo.permissionmanager/com.vivo.permissionmanager.activity.BgStartUpManagerActivity",
                        "com.iqoo.secure/com.iqoo.secure.ui.phoneoptimize.BgStartUpManager",
                        "com.iqoo.secure/com.iqoo.secure.ui.phoneoptimize.AddWhiteListActivity");
            case "samsung":
                return Arrays.asList(
                        "com.samsung.android.lool/com.samsung.android.sm.battery.ui.BatteryActivity",
                        "com.samsung.android.sm/com.samsung.android.sm.ui.battery.BatteryActivity");
            case "asus":
                return Arrays.asList(
                        "com.asus.mobilemanager/com.asus.mobilemanager.autostart.AutoStartActivity",
                        "com.asus.mobilemanager/com.asus.mobilemanager.MainActivity");
            case "meizu":
                return Collections.singletonList(ACTION + "com.meizu.safe.security.SHOW_APPSEC");
            case "letv": case "leeco":
                return Collections.singletonList("com.letv.android.letvsafe/com.letv.android.letvsafe.AutobootManageActivity");
            default:
                return Collections.emptyList();
        }
    }

    // The intents for manufacturerScreens, with what those screens read to open on this app.
    private static List<Intent> manufacturerIntents(String manufacturer, String packageName) {
        List<Intent> intents = new ArrayList<>();
        for (String screen : manufacturerScreens(manufacturer)) {
            Intent intent;
            if (screen.startsWith(ACTION)) {
                intent = new Intent(screen.substring(ACTION.length())).addCategory(Intent.CATEGORY_DEFAULT);
            } else {
                ComponentName component = ComponentName.unflattenFromString(screen);
                if (component == null) continue;
                intent = new Intent().setComponent(component);
            }
            intents.add(intent.putExtra("package_name", packageName).putExtra("packageName", packageName)
                    .putExtra("package_label", "FreeTunnel"));
        }
        return intents;
    }

    // Starts it from the app's screen; false where nothing answers it, or what does is not exported to other apps.
    private static boolean start(Context context, Intent intent) {
        try {
            context.startActivity(intent);
            return true;
        } catch (ActivityNotFoundException | SecurityException | IllegalArgumentException notThere) {
            return false;
        }
    }
}
