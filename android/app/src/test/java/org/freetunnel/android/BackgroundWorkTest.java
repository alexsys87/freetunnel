package org.freetunnel.android;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import java.util.Arrays;
import java.util.HashSet;
import java.util.List;

import org.junit.Test;

public class BackgroundWorkTest {
    @Test public void stockAndUnknownMakersHaveNoScreenOfTheirOwn() {
        for (String maker : Arrays.asList("Google", "motorola", "Nokia", "", "  ", null)) {
            assertTrue(String.valueOf(maker), BackgroundWork.manufacturerScreens(maker).isEmpty());
        }
    }

    @Test public void theMakerIsMatchedInAnyCase() {
        assertEquals(BackgroundWork.manufacturerScreens("xiaomi"), BackgroundWork.manufacturerScreens("Xiaomi"));
        assertEquals(BackgroundWork.manufacturerScreens("xiaomi"), BackgroundWork.manufacturerScreens(" XIAOMI "));
        assertEquals(BackgroundWork.manufacturerScreens("samsung"), BackgroundWork.manufacturerScreens("SAMSUNG"));
    }

    @Test public void autostartComesFirstWhereTheFirmwareHasIt() {
        assertEquals("com.miui.securitycenter/com.miui.permcenter.autostart.AutoStartManagementActivity",
                BackgroundWork.manufacturerScreens("Xiaomi").get(0));
        assertEquals(BackgroundWork.manufacturerScreens("Xiaomi"), BackgroundWork.manufacturerScreens("Redmi"));
        assertEquals(BackgroundWork.manufacturerScreens("Xiaomi"), BackgroundWork.manufacturerScreens("POCO"));
        assertTrue(BackgroundWork.manufacturerScreens("HUAWEI").get(0).contains(".startupmgr."));
        assertTrue(BackgroundWork.manufacturerScreens("HONOR").get(0).startsWith("com.hihonor.systemmanager/"));
    }

    @Test public void everyScreenIsAComponentOrAnAction() {
        for (String maker : Arrays.asList("xiaomi", "huawei", "honor", "oppo", "realme", "oneplus", "vivo", "iqoo", "samsung", "asus",
                "meizu", "letv", "leeco")) {
            List<String> screens = BackgroundWork.manufacturerScreens(maker);
            assertFalse(maker, screens.isEmpty());
            assertEquals(maker + ": none twice", screens.size(), new HashSet<>(screens).size());
            for (String screen : screens) {
                if (screen.startsWith(BackgroundWork.ACTION)) {
                    assertTrue(screen, screen.length() > BackgroundWork.ACTION.length());
                    continue;
                }
                String[] parts = screen.split("/", -1);
                assertEquals(screen, 2, parts.length);
                assertTrue(screen, parts[0].matches("[a-z][a-z0-9_]*(\\.[a-z0-9_]+)+"));
                // A full class name, in the package or not: unflattenFromString takes both.
                assertTrue(screen, parts[1].matches("[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z0-9_]+)+"));
            }
        }
    }
}
