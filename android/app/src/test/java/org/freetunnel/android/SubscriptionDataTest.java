package org.freetunnel.android;

import org.json.JSONArray;
import org.json.JSONObject;
import org.junit.Test;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Base64;
import java.util.List;

import static org.junit.Assert.*;

/** Subscriptions as the desktop follows them: tests/test_subscription.cpp and tests/test_subscription_fetcher.cpp. */
public class SubscriptionDataTest {
    private static JSONObject doc() throws Exception {
        return new JSONObject("{\"version\":1,\"hostname\":\"vpn.example.org\",\"address\":\"192.0.2.1:443\",\"username\":\"user\",\"password\":\"secret\"}");
    }

    private static byte[] bytes(JSONObject json) { return json.toString().getBytes(StandardCharsets.UTF_8); }

    private static SubscriptionData.Failure failureOf(ThrowingRunnable run) {
        try { run.run(); }
        catch (SubscriptionData.FetchException e) { return e.failure; }
        catch (Exception other) { throw new AssertionError("not a FetchException: " + other); }
        throw new AssertionError("nothing thrown");
    }

    private interface ThrowingRunnable { void run() throws Exception; }

    // ---- The document ----

    @Test public void aNewConfigTakesEverythingTheDocumentGives() throws Exception {
        JSONObject full = doc().put("name", "Office").put("has_ipv6", false).put("anti_dpi", true).put("upstream_protocol", "http3")
                .put("dns_upstreams", new JSONArray("[\"1.1.1.1\", \"8.8.8.8\"]")).put("custom_sni", "cdn.example.org")
                .put("client_random_prefix", "aabb").put("certificate", CertificateVectors.LEAF_PEM);
        SubscriptionData.Document made = SubscriptionData.apply(bytes(full), null);
        assertEquals("Office", made.name);
        ConfigForm.Fields f = ConfigForm.read(made.toml);
        assertEquals("vpn.example.org", f.hostname);
        assertEquals("192.0.2.1:443", f.addresses);
        assertEquals("user", f.username);
        assertEquals("secret", f.password);
        assertFalse(f.allowIpv6);
        assertTrue(f.antiDpi);
        assertEquals("http3", f.protocol);
        assertEquals("1.1.1.1, 8.8.8.8", f.dns);
        assertEquals("cdn.example.org", f.customSni);
        assertEquals("aabb", f.clientRandom);
        assertEquals(CertificateVectors.LEAF_PEM.trim(), f.certificate.trim());
        assertFalse(f.skipVerification);
        // No name: the server's.
        assertEquals("vpn.example.org", SubscriptionData.apply(bytes(doc()), null).name);
    }

    @Test public void aRefreshKeepsTheUsersRoutingDnsAndTransport() throws Exception {
        String original = SubscriptionData.apply(bytes(doc()), null).toml;
        ConfigForm.Fields local = ConfigForm.read(original);
        local.dns = "1.1.1.1"; local.protocol = "http3"; local.antiDpi = true; local.allowIpv6 = false;
        original = ConfigForm.write(original, local);
        JSONObject next = doc().put("password", "changed").put("dns_upstreams", new JSONArray("[\"8.8.8.8\"]"))
                .put("has_ipv6", true).put("anti_dpi", false).put("upstream_protocol", "http2");
        ConfigForm.Fields result = ConfigForm.read(SubscriptionData.apply(bytes(next), original).toml);
        assertEquals("changed", result.password);
        assertEquals("1.1.1.1", result.dns);
        assertEquals("http3", result.protocol);
        assertTrue(result.antiDpi);
        assertFalse(result.allowIpv6);
    }

    // The desktop does not read tls_profile from a document: a config keeps the profile it has.
    @Test public void theDocumentsTlsProfileIsNotRead() throws Exception {
        String created = SubscriptionData.apply(bytes(doc().put("tls_profile", "firefox")), null).toml;
        assertFalse(created, created.contains("tls_profile"));
        String withProfile = created.replace("[endpoint]\n", "[endpoint]\ntls_profile = \"safari\"\n");
        String refreshed = SubscriptionData.apply(bytes(doc().put("tls_profile", "firefox").put("password", "new")), withProfile).toml;
        assertTrue(refreshed, refreshed.contains("tls_profile = \"safari\""));
        assertFalse(refreshed, refreshed.contains("firefox"));
    }

    @Test public void badTypesAndSecurityDowngradesAreRefusedWithTheDesktopsAnswer() throws Exception {
        Object[][] rows = {
                {"version", true, SubscriptionData.Failure.INVALID},
                {"version", 1.5, SubscriptionData.Failure.INVALID},
                {"version", 0, SubscriptionData.Failure.INVALID},
                {"version", 2, SubscriptionData.Failure.NEWER_FORMAT},
                {"skip_verification", true, SubscriptionData.Failure.INVALID},
                {"has_ipv6", "false", SubscriptionData.Failure.INVALID},
                {"password", 23, SubscriptionData.Failure.INVALID},
                {"password", "", SubscriptionData.Failure.INVALID},
                {"upstream_protocol", "http1", SubscriptionData.Failure.INVALID},
                {"client_random_auth_key", "aabb", SubscriptionData.Failure.NEWER_CORE},
                {"address", "example.org/path", SubscriptionData.Failure.INVALID},
                {"certificate", "no certificate here", SubscriptionData.Failure.INVALID},
                {"dns_upstreams", "1.1.1.1", SubscriptionData.Failure.INVALID},
        };
        for (Object[] row : rows) {
            JSONObject invalid = doc().put((String) row[0], row[1]);
            assertEquals(row[0] + "=" + row[1], row[2], failureOf(() -> SubscriptionData.apply(bytes(invalid), null)));
        }
        JSONObject noVersion = doc();
        noVersion.remove("version");
        assertEquals(SubscriptionData.Failure.INVALID, failureOf(() -> SubscriptionData.apply(bytes(noVersion), null)));
        // skip_verification false is no downgrade, and an empty key is no key.
        assertNotNull(SubscriptionData.apply(bytes(doc().put("skip_verification", false).put("client_random_auth_key", "")), null));
        byte[] bom = ("﻿" + doc()).getBytes(StandardCharsets.UTF_8);
        assertEquals(SubscriptionData.Failure.INVALID, failureOf(() -> SubscriptionData.apply(bom, null)));
        assertEquals(SubscriptionData.Failure.INVALID, failureOf(() -> SubscriptionData.apply(new byte[SubscriptionData.MAX_BYTES + 1], null)));
    }

    // ---- The address ----

    @Test public void theAddressIsHeldToTheDesktopsRules() throws Exception {
        for (String bad : new String[]{"http://user:secret@example.org", "https://user%3Aextra:secret@example.org",
                "https://example.org:0/", "https:///nohost", "ftp://example.org", "", "https://example.org/a b",
                "https://example.org/a\tb", "https://example.org/a b", "https://example.org/a​b",
                "https://example.org/a‮b", "https://example.org/a\u0085b", "https://example.org/a\ud800b"})
            assertEquals(bad, SubscriptionData.Failure.BAD_ADDRESS, failureOf(() -> SubscriptionData.address(bad)));
        assertEquals(SubscriptionData.Failure.BAD_ADDRESS, failureOf(() -> SubscriptionData.address(null)));
        String head = "https://example.org/";
        StringBuilder fill = new StringBuilder(head);
        while (fill.length() < 2048) fill.append('a');
        assertNotNull(SubscriptionData.address(fill.toString()));
        String tooLong = fill + "a";
        assertEquals(SubscriptionData.Failure.BAD_ADDRESS, failureOf(() -> SubscriptionData.address(tooLong)));
    }

    // What the question before a fetch shows: the host, never the credentials.
    @Test public void theOriginHasNoCredentials() throws Exception {
        assertEquals("sub.example.com", SubscriptionData.origin("https://alice:s3cret@sub.example.com/path?token=x"));
        assertEquals("sub.example.com:8443", SubscriptionData.origin("https://alice:s3cret@sub.example.com:8443/"));
    }

    // ---- The fetch ----

    private static HttpURLConnection reply(URI uri, int status, String location, byte[] body) throws IOException {
        return new HttpURLConnection(uri.toURL()) {
            @Override public int getResponseCode() { return status; }
            @Override public String getHeaderField(String name) { return location; }
            @Override public InputStream getInputStream() { return new ByteArrayInputStream(body == null ? new byte[0] : body); }
            @Override public void connect() { }
            @Override public void disconnect() { }
            @Override public boolean usingProxy() { return false; }
        };
    }

    private static final PinnedHttps.Dialer NEVER = (host, port, timeout) -> { throw new AssertionError("dialed"); };

    @Test public void credentialsNeverReachARedirectAndAnEscapedPathIsKept() throws Exception {
        List<URI> urls = new ArrayList<>();
        SubscriptionData.Request request = SubscriptionData.requestFor("https://user:p%2Bass@example.org/a%2Fb?key=a%2Bb", SubscriptionData.Trust.NONE);
        assertEquals(SubscriptionData.Failure.INVALID, failureOf(() -> SubscriptionData.fetch(request, uri -> {
            urls.add(uri);
            return reply(uri, 302, "https://other.example.org/", null);
        }, NEVER, 1000)));
        assertEquals(1, urls.size());
        assertNull(urls.get(0).getUserInfo());
        assertEquals("/a%2Fb", urls.get(0).getRawPath());
        assertEquals("key=a%2Bb", urls.get(0).getRawQuery());
    }

    @Test public void aRelativeRedirectFromAnEmptyPathIsFollowedOnTheSameOrigin() throws Exception {
        List<URI> urls = new ArrayList<>();
        byte[] body = "{\"version\":1}".getBytes(StandardCharsets.UTF_8);
        byte[] got = SubscriptionData.fetch(SubscriptionData.requestFor("https://sub.example.com", SubscriptionData.Trust.NONE), uri -> {
            urls.add(uri);
            boolean first = urls.size() == 1;
            return reply(uri, first ? 302 : 200, first ? "v1/sub" : null, body);
        }, NEVER, 1000);
        assertArrayEquals(body, got);
        assertEquals(2, urls.size());
        assertEquals("https://sub.example.com/v1/sub", urls.get(1).toString());
    }

    @Test public void aRedirectFromAnEmptyPathKeepsItsSlash() throws Exception {
        assertEquals("https://sub.example.com/v1/sub", SubscriptionData.resolveRedirect(new URI("https://sub.example.com"), "v1/sub").toString());
        assertEquals("https://sub.example.com/v1/sub", SubscriptionData.resolveRedirect(new URI("https://sub.example.com?x=1"), "v1/sub").toString());
        assertEquals("https://sub.example.com:8443/a?b=2", SubscriptionData.resolveRedirect(new URI("https://sub.example.com:8443?x=1"), "/a?b=2").toString());
        assertEquals("https://sub.example.com/a/c", SubscriptionData.resolveRedirect(new URI("https://sub.example.com/a/b?x=1"), "c").toString());
    }

    @Test public void eachStatusGetsTheDesktopsAnswer() {
        assertEquals(SubscriptionData.Failure.DENIED, SubscriptionData.statusFailure(401));
        for (int status : new int[]{403, 404, 405, 407}) assertEquals(SubscriptionData.Failure.NO_UPDATES, SubscriptionData.statusFailure(status));
        for (int status : new int[]{500, 502, 503, 599}) assertEquals(SubscriptionData.Failure.OFFLINE, SubscriptionData.statusFailure(status));
        for (int status : new int[]{204, 400, 418}) assertEquals(SubscriptionData.Failure.INVALID, SubscriptionData.statusFailure(status));
    }

    @Test public void loadTellsTheNetworkFromTheServer() throws Exception {
        SubscriptionData.Request request = SubscriptionData.requestFor("https://sub.example.com/s", SubscriptionData.Trust.NONE);
        assertEquals(SubscriptionData.Failure.OFFLINE, failureOf(() -> SubscriptionData.load(request, null,
                uri -> { throw new java.net.UnknownHostException("sub.example.com"); }, NEVER, 1000)));
        assertEquals(SubscriptionData.Failure.DENIED, failureOf(() -> SubscriptionData.load(request, null,
                uri -> reply(uri, 401, null, null), NEVER, 1000)));
        byte[] html = "<html>".getBytes(StandardCharsets.UTF_8);
        assertEquals(SubscriptionData.Failure.INVALID, failureOf(() -> SubscriptionData.load(request, null,
                uri -> reply(uri, 200, null, html), NEVER, 1000)));
        assertEquals(SubscriptionData.Failure.INVALID, failureOf(() -> SubscriptionData.load(request, null,
                uri -> reply(uri, 200, null, new byte[SubscriptionData.MAX_BYTES + 1]), NEVER, 1000)));
        byte[] good = bytes(doc());
        SubscriptionData.Document made = SubscriptionData.load(request, null, uri -> reply(uri, 200, null, good), NEVER, 1000);
        assertEquals("vpn.example.org", ConfigForm.read(made.toml).hostname);
    }

    @Test public void anUnpinnedFetchGoesThroughTheSystemAndNeverDials() throws Exception {
        byte[] body = "{\"version\":1}".getBytes(StandardCharsets.UTF_8);
        SubscriptionData.Connections stub = uri -> reply(uri, 200, null, body);
        assertArrayEquals(body, SubscriptionData.fetch(SubscriptionData.requestFor("https://sub.example.com/s", SubscriptionData.Trust.NONE), stub, NEVER, 1000));
        // A certificate for another host: the system's too.
        assertArrayEquals(body, SubscriptionData.fetch(SubscriptionData.requestFor("https://sub.example.com/s",
                trust("vpn.test", "127.0.0.1:8443", CertificateVectors.LEAF_PEM)), stub, NEVER, 1000));
    }

    @Test public void aPinnedFetchWithNoPinsIsRefusedBeforeItDials() {
        SubscriptionData.Request request = SubscriptionData.requestFor("https://vpn.test/sub",
                trust("vpn.test", "127.0.0.1:8443", CertificateVectors.pemBlock("CERTIFICATE", new byte[3])));
        assertTrue(request.pinned);
        assertEquals(SubscriptionData.Failure.BAD_PIN, failureOf(() -> SubscriptionData.fetch(request,
                uri -> { throw new AssertionError("connected"); }, NEVER, 1000)));
    }

    @Test public void theFetchHasTheDesktopsDeadline() {
        assertEquals(20000, SubscriptionData.TIMEOUT_MS);
    }

    // ---- Pinning (the desktop's rows, tests/test_subscription_fetcher.cpp) ----

    private static SubscriptionData.Trust trust(String hostname, String addresses, String certificate) {
        return new SubscriptionData.Trust(hostname, addresses, certificate);
    }

    @Test public void aPinnedRequestNeedsTheConfigsHostnameAndACertificate() throws Exception {
        String url = "https://alice:s3cret@vpn.test/sub";
        SubscriptionData.Request request = SubscriptionData.requestFor(url, trust("VPN.Test", "127.0.0.1:8443, 10.0.0.1:443", CertificateVectors.LEAF_PEM));
        assertTrue(request.pinned);
        assertEquals(1, request.pins.size());
        assertArrayEquals(CertificateVectors.LEAF_DER, request.pins.get(0).getEncoded());
        assertEquals("VPN.Test", request.verifyName);
        assertEquals("127.0.0.1", request.connectHost);
        assertEquals(8443, request.connectPort);

        // Another host, even one under the hostname: the system's CAs, and DNS.
        SubscriptionData.Request other = SubscriptionData.requestFor("https://alice:s3cret@sub.vpn.test/sub", trust("VPN.Test", "127.0.0.1:8443", CertificateVectors.LEAF_PEM));
        assertFalse(other.pinned);
        assertNull(other.connectHost);

        // No certificate, or blank lines for one: nothing to pin.
        assertFalse(SubscriptionData.requestFor(url, trust("vpn.test", "127.0.0.1:8443", "\n  \n")).pinned);
        assertFalse(SubscriptionData.requestFor(url, trust("vpn.test", "127.0.0.1:8443", "")).pinned);
        assertFalse(SubscriptionData.requestFor(url, SubscriptionData.Trust.NONE).pinned);
        assertFalse(SubscriptionData.requestFor(url, null).pinned);

        // An IDN is the same host whichever form either side writes it in, and so is an IPv6 literal.
        String ace = java.net.IDN.toASCII("пример.test");
        assertTrue(SubscriptionData.requestFor("https://" + ace + "/s", trust("пример.test", "", CertificateVectors.LEAF_PEM)).pinned);
        assertTrue(SubscriptionData.requestFor("https://[2001:db8::1]/s", trust("2001:db8::1", "", CertificateVectors.LEAF_PEM)).pinned);
        assertFalse(SubscriptionData.requestFor("https://[2001:db8::2]/s", trust("2001:db8::1", "", CertificateVectors.LEAF_PEM)).pinned);
        assertFalse(SubscriptionData.requestFor("not a url", trust("vpn.test", "", CertificateVectors.LEAF_PEM)).pinned);
        assertFalse(SubscriptionData.requestFor(null, trust("vpn.test", "", CertificateVectors.LEAF_PEM)).pinned);
    }

    @Test public void aPinnedRequestConnectsToTheFirstAddress() {
        String[][] rows = {
                {"1.2.3.4:443, 5.6.7.8:443", "1.2.3.4", "443"},
                {"[2001:db8::1]:8443", "2001:db8::1", "8443"},
                {" vpn.example.com:9443 ", "vpn.example.com", "9443"},
                {"1.2.3.4", null, "-1"},
                {"", null, "-1"},
                {"1.2.3.4:0", null, "-1"},
                {"1.2.3.4:65536", null, "-1"},
                {"nonsense, 5.6.7.8:443", null, "-1"},
        };
        for (String[] row : rows) {
            SubscriptionData.Request request = SubscriptionData.requestFor("https://alice:s3cret@vpn.test:1111/sub", trust("vpn.test", row[0], CertificateVectors.LEAF_PEM));
            assertTrue(row[0], request.pinned);
            assertEquals(row[0], row[1], request.connectHost);
            assertEquals(row[0], Integer.parseInt(row[2]), request.connectPort);
        }
    }

    @Test public void certificatesThatCannotBeReadArePinnedWithNoPins() {
        String garbage = CertificateVectors.pemBlock("CERTIFICATE", new byte[3]);
        String shaped = CertificateVectors.pemBlock("CERTIFICATE", new byte[]{0x30, 0x0b, 0x30, 0x02, 0x05, 0x00, 0x30, 0x02, 0x05, 0x00, 0x03, 0x01, 0x00});
        for (String pem : new String[]{garbage, shaped, garbage + shaped}) {
            SubscriptionData.Request request = SubscriptionData.requestFor("https://vpn.test/sub", trust("vpn.test", "127.0.0.1:8443", pem));
            assertTrue(request.pinned);
            assertTrue(request.pins.isEmpty());
        }
        assertEquals(2, SubscriptionData.requestFor("https://vpn.test/sub", trust("vpn.test", "127.0.0.1:8443", CertificateVectors.CHAIN_PEM)).pins.size());
    }

    @Test public void hostKeyIsAceInLowerCase() {
        assertEquals("vpn.test", SubscriptionData.hostKey("VPN.Test"));
        assertEquals("xn--e1afmkfd.test", SubscriptionData.hostKey("пример.TEST"));
        assertEquals("2001:db8::1", SubscriptionData.hostKey("2001:DB8::1"));
    }

    // ---- What imported text offers ----

    // A link as TrustTunnel writes one: version 2, a server, its certificate when it has one, the subscription, and a key when given.
    private static String link(byte[] certificate, String authKey) {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        field(out, 0, new byte[]{2});
        field(out, 1, "vpn.example.com".getBytes(StandardCharsets.UTF_8));
        field(out, 5, "alice".getBytes(StandardCharsets.UTF_8));
        field(out, 6, "secret".getBytes(StandardCharsets.UTF_8));
        field(out, 2, "1.2.3.4:443".getBytes(StandardCharsets.UTF_8));
        field(out, 2, "5.6.7.8:443".getBytes(StandardCharsets.UTF_8));
        if (certificate != null) field(out, 8, certificate);
        field(out, 14, "https://alice:s3cret@vpn.example.com/subscription".getBytes(StandardCharsets.UTF_8));
        if (authKey != null) field(out, 15, authKey.getBytes(StandardCharsets.UTF_8));
        return "tt://?" + Base64.getUrlEncoder().withoutPadding().encodeToString(out.toByteArray());
    }

    private static void field(ByteArrayOutputStream out, int tag, byte[] value) {
        out.write(tag);
        if (value.length < 64) out.write(value.length);
        else { out.write(0x40 | (value.length >>> 8)); out.write(value.length & 0xff); }
        out.write(value, 0, value.length);
    }

    @Test public void aLinksSubscriptionComesWithTheServerItNames() throws Exception {
        SubscriptionData.Offer pinned = SubscriptionData.offer(link(CertificateVectors.LEAF_DER, null));
        assertEquals("https://alice:s3cret@vpn.example.com/subscription", pinned.url);
        assertEquals("vpn.example.com", pinned.trust.hostname);
        assertEquals("1.2.3.4:443, 5.6.7.8:443", pinned.trust.addresses);
        assertEquals(CertificateVectors.LEAF_PEM.trim(), pinned.trust.certificate.trim());
        SubscriptionData.Request request = SubscriptionData.requestFor(pinned.url, pinned.trust);
        assertTrue(request.pinned);
        assertEquals("1.2.3.4", request.connectHost);

        // A link with no certificate, or whose certificate is a key (which is dropped), pins nothing.
        for (byte[] none : new byte[][]{null, CertificateVectors.PKCS8_DER}) {
            SubscriptionData.Offer open = SubscriptionData.offer(link(none, null));
            assertEquals("", open.trust.certificate);
            assertFalse(SubscriptionData.requestFor(open.url, open.trust).pinned);
        }
        // An empty key is no key.
        assertNotNull(SubscriptionData.offer(link(null, "")));
    }

    // As the desktop's subscriptionAuthKeyRefusal: the config a subscription makes could not carry the key.
    @Test public void aKeyBesideTheSubscriptionIsRefused() {
        try {
            SubscriptionData.offer(link(null, "aabbccdd"));
            fail("a key beside a subscription was taken");
        } catch (DeepLinkImport.ParseException refused) {
            assertEquals(R.string.subscription_auth_key_refused, refused.messageResource);
        }
        try {
            SubscriptionData.offer("[endpoint]\nclient_random_auth_key = \"aa\"\nsubscription_url = \"https://vpn.example.com/s\"\n");
            fail("a key beside a subscription was taken");
        } catch (DeepLinkImport.ParseException refused) {
            assertEquals(R.string.subscription_auth_key_refused, refused.messageResource);
        }
    }

    @Test public void textWithNoSubscriptionOffersNothing() throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        field(out, 0, new byte[]{1});
        field(out, 1, "vpn.example.com".getBytes(StandardCharsets.UTF_8));
        field(out, 5, "alice".getBytes(StandardCharsets.UTF_8));
        field(out, 6, "secret".getBytes(StandardCharsets.UTF_8));
        field(out, 2, "1.2.3.4:443".getBytes(StandardCharsets.UTF_8));
        assertNull(SubscriptionData.offer("tt://?" + Base64.getUrlEncoder().withoutPadding().encodeToString(out.toByteArray())));
        assertNull(SubscriptionData.offer("[endpoint]\nhostname = \"vpn.example.com\"\n"));
        // Not TOML at all: the import says what is wrong with it, not the subscription.
        assertNull(SubscriptionData.offer("this is = = not toml"));
        // A key with no subscription is the import's to take.
        assertNull(SubscriptionData.offer("[endpoint]\nclient_random_auth_key = \"aa\"\n"));
    }

    @Test public void aTomlsSubscriptionComesWithTheServerItNames() throws Exception {
        String toml = "[endpoint]\nhostname = \"vpn.example.com\"\naddresses = [\" 1.2.3.4:443 \", \"\", \"5.6.7.8:443\"]\n"
                + "subscription_url = \"https://alice:s3cret@vpn.example.com/subscription\"\n"
                + "certificate = \"\"\"\n" + CertificateVectors.LEAF_PEM + "\"\"\"\n";
        SubscriptionData.Offer offer = SubscriptionData.offer(toml);
        assertEquals("https://alice:s3cret@vpn.example.com/subscription", offer.url);
        assertEquals("vpn.example.com", offer.trust.hostname);
        assertEquals("1.2.3.4:443, 5.6.7.8:443", offer.trust.addresses);
        assertEquals(CertificateVectors.LEAF_PEM.trim(), offer.trust.certificate.trim());
        assertTrue(SubscriptionData.requestFor(offer.url, offer.trust).pinned);
        // Values of another type are missing, not an error; the subscription still reads.
        SubscriptionData.Offer odd = SubscriptionData.offer("[endpoint]\nhostname = 5\naddresses = \"9.9.9.9:443\"\ncertificate = [1]\n"
                + "subscription_url = \"https://vpn.example.com/s\"\n");
        assertEquals("", odd.trust.hostname);
        assertEquals("9.9.9.9:443", odd.trust.addresses);
        assertEquals("", odd.trust.certificate);
        // Where TrustTunnel 1.3 writes the address: the endpoint's export, and the client's own config.
        assertEquals("https://vpn.example.com/s", SubscriptionData.offer("subscription_url = \"https://vpn.example.com/s\"\n").url);
        assertEquals("https://vpn.example.com/s", SubscriptionData.offer("[endpoint.subscription]\nurl = \"https://vpn.example.com/s\"\n").url);
        try {
            SubscriptionData.offer("[endpoint]\nsubscription_url = \"http://vpn.example.com/s\"\n");
            fail("an http address was taken");
        } catch (DeepLinkImport.ParseException refused) {
            assertEquals(R.string.text_the_link_contains_an_invalid_subscription_address, refused.messageResource);
        }
    }

    @Test public void aConfigTrustsItsOwnHostnameAddressesAndCertificate() {
        ConfigForm.Fields f = new ConfigForm.Fields();
        f.hostname = "vpn.test"; f.addresses = "127.0.0.1:8443, 10.0.0.1:443"; f.username = "alice"; f.password = "secret";
        f.certificate = CertificateVectors.LEAF_PEM;
        SubscriptionData.Trust trust = SubscriptionData.Trust.ofConfig(ConfigForm.write(null, f));
        assertEquals("vpn.test", trust.hostname);
        assertEquals("127.0.0.1:8443, 10.0.0.1:443", trust.addresses);
        assertEquals(CertificateVectors.LEAF_PEM.trim(), trust.certificate.trim());
        SubscriptionData.Trust none = SubscriptionData.Trust.ofConfig("");
        assertEquals("", none.hostname);
        assertEquals("", none.certificate);
    }
}
