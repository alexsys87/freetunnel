package org.freetunnel.android;

import org.json.JSONArray;
import org.json.JSONObject;
import org.tomlj.Toml;
import org.tomlj.TomlArray;
import org.tomlj.TomlParseResult;
import org.tomlj.TomlTable;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.IDN;
import java.net.URI;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.security.cert.CertificateException;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Base64;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.TimeUnit;

import javax.net.ssl.SSLHandshakeException;

/**
 * TrustTunnel subscriptions (endpoint 1.3.0 and later), as the desktop follows them (src/core/Subscription.cpp and
 * SubscriptionFetcher.cpp): the address, which holds the VPN credentials and is kept only in the encrypted ConfigStore;
 * one fetch of it over HTTPS; and the config its JSON document makes or updates. Every failure is one of the desktop's
 * few answers (Failure), and its message never holds the address or its credentials.
 */
final class SubscriptionData {
    static final int MAX_BYTES = 65536;
    // The whole fetch, redirects included, as the desktop's kFetchTimeoutMs.
    static final int TIMEOUT_MS = 20000;
    // The format version this app reads (the desktop's kSubscriptionMaxVersion).
    static final int MAX_VERSION = 1;

    private SubscriptionData() { }

    /** What the user is told, as the desktop's SubscriptionFetcher words it: few answers, since many outcomes mean the same. */
    enum Failure {
        BAD_ADDRESS(R.string.subscription_bad_address),
        BAD_PIN(R.string.subscription_bad_pin),
        OFFLINE(R.string.subscription_offline),
        UNTRUSTED(R.string.subscription_untrusted),
        DENIED(R.string.subscription_denied),
        NO_UPDATES(R.string.subscription_no_updates),
        INVALID(R.string.subscription_invalid),
        NEWER_FORMAT(R.string.subscription_newer_format),
        NEWER_CORE(R.string.subscription_newer_core);

        final int message;
        Failure(int message) { this.message = message; }
    }

    /** A fetch or a document that failed, and why. */
    static class FetchException extends IOException {
        final Failure failure;
        FetchException(Failure failure) {
            super(failure.name());
            this.failure = failure;
        }
    }

    /** A reply larger than MAX_BYTES: an invalid update, not a network's failure. */
    static final class TooLarge extends FetchException {
        TooLarge() { super(Failure.INVALID); }
    }

    /** The config a document makes or updates, and the name it gives a new one. */
    static final class Document {
        final String name, toml;
        Document(String name, String toml) { this.name = name; this.toml = toml; }
    }

    /**
     * The address, checked as the desktop's parseSubscriptionUrl checks it: https, a host, a port that is one, text a
     * link may hold, and a user name that Basic credentials can carry (no colon in it).
     */
    static URI address(String source) throws FetchException {
        if (source == null || !source.startsWith("https://") || !DeepLinkImport.isSubscriptionText(source))
            throw new FetchException(Failure.BAD_ADDRESS);
        URI uri;
        try { uri = new URI(source); }
        catch (Exception invalid) { throw new FetchException(Failure.BAD_ADDRESS); }
        if (!"https".equals(uri.getScheme()) || uri.getHost() == null || uri.getHost().isEmpty()
                || uri.getPort() == 0 || uri.getPort() > 65535)
            throw new FetchException(Failure.BAD_ADDRESS);
        if (uri.getRawUserInfo() != null) {
            try {
                String rawUser = uri.getRawUserInfo().split(":", 2)[0];
                String user = URLDecoder.decode(rawUser.replace("+", "%2B"), "UTF-8");
                if (user.contains(":")) throw new FetchException(Failure.BAD_ADDRESS);
            } catch (FetchException refused) {
                throw refused;
            } catch (Exception undecodable) {
                throw new FetchException(Failure.BAD_ADDRESS);
            }
            String info = uri.getUserInfo();
            if (info != null && info.chars().anyMatch(c -> c < 32 || c == 127)) throw new FetchException(Failure.BAD_ADDRESS);
        }
        return uri;
    }

    /** The address's host, for the question before a fetch: never its credentials. */
    static String origin(String source) throws FetchException {
        URI uri = address(source);
        return uri.getPort() < 0 ? uri.getHost() : uri.getHost() + ":" + uri.getPort();
    }

    /**
     * What a config trusts a subscription fetch with, as the desktop's trust source (subscriptionRequestFor): its
     * hostname, its addresses as typed and its certificate as PEM, all "" for none.
     */
    static final class Trust {
        final String hostname, addresses, certificate;
        static final Trust NONE = new Trust("", "", "");
        Trust(String hostname, String addresses, String certificate) {
            this.hostname = hostname; this.addresses = addresses; this.certificate = certificate;
        }
        static Trust ofConfig(String toml) {
            ConfigForm.Fields f = ConfigForm.read(toml);
            return new Trust(f.hostname, f.addresses, f.certificate);
        }
    }

    /** A subscription address found in imported text, and what the same text trusts it with. */
    static final class Offer {
        final String url;
        final Trust trust;
        Offer(String url, Trust trust) { this.url = url; this.trust = trust; }
    }

    /**
     * One fetch, decided: the address, and whether it trusts the config's certificates alone (pinned) and where it
     * connects. Without pinning, the system's CAs and DNS. The desktop's SubscriptionFetchRequest.
     */
    static final class Request {
        final String source;
        final boolean pinned;
        final List<X509Certificate> pins;
        // The name the certificate has to carry, and the SNI, as the config writes it.
        final String verifyName;
        // Where to connect instead of the address's own host and port: null and -1 for the address's own.
        final String connectHost;
        final int connectPort;
        Request(String source, boolean pinned, List<X509Certificate> pins, String verifyName, String connectHost, int connectPort) {
            this.source = source; this.pinned = pinned; this.pins = pins; this.verifyName = verifyName;
            this.connectHost = connectHost; this.connectPort = connectPort;
        }
    }

    /** What a server answered: the status, a redirect's Location, and the body of a 200 (null for any other status). */
    static final class Reply {
        final int status;
        final String location;
        final byte[] body;
        Reply(int status, String location, byte[] body) { this.status = status; this.location = location; this.body = body; }
    }

    // A host as it names a server: in ACE form and in lower case, as the desktop's hostKey, so that the address's host
    // and the config's hostname compare equal however each is written. One with no ACE form, such as an IP address, in
    // lower case alone.
    static String hostKey(String host) {
        String ace = host;
        try {
            String converted = IDN.toASCII(host, IDN.ALLOW_UNASSIGNED);
            if (!converted.isEmpty()) ace = converted;
        } catch (RuntimeException notAName) { }
        return ace.toLowerCase(Locale.ROOT);
    }

    /**
     * The fetch of source with what trust vouches for, by the desktop's rule (subscriptionRequestFor): when the
     * address's host is the config's hostname, in ACE form and in any case, and the config pins a certificate, the
     * fetch trusts that certificate alone and connects to the config's first address, as the core does: the
     * endpoint's name need not resolve and its certificate is often self-signed. A subdomain of the hostname is
     * another host and is not pinned. Never throws: once the host matches, a failure to read the config's
     * certificates pins the fetch to none, which it refuses (BAD_PIN).
     */
    static Request requestFor(String source, Trust trust) {
        Request plain = new Request(source, false, Collections.<X509Certificate>emptyList(), "", null, -1);
        if (trust == null || Certificates.blank(trust.certificate)) return plain;
        try {
            String host = new URI(source).getHost();
            if (host != null && host.startsWith("[") && host.endsWith("]")) host = host.substring(1, host.length() - 1);
            if (host == null || host.isEmpty() || !hostKey(host).equals(hostKey(trust.hostname))) return plain;
        } catch (Exception notAnAddress) {
            return plain;
        }
        try {
            List<X509Certificate> pins = pinsFrom(trust.certificate);
            // The first address the core could use. Without one, the address's own host: still pinned.
            String first = trust.addresses.split(",", -1)[0].trim();
            String connectHost = null;
            int connectPort = -1;
            if (ConfigForm.validAddress(first)) {
                int colon = first.lastIndexOf(':');
                String name = first.substring(0, colon).trim();
                if (name.startsWith("[") && name.endsWith("]")) name = name.substring(1, name.length() - 1);
                if (!name.isEmpty()) { connectHost = name; connectPort = Integer.parseInt(first.substring(colon + 1)); }
            }
            return new Request(source, true, pins, trust.hostname, connectHost, connectPort);
        } catch (Exception unusable) {
            return new Request(source, true, Collections.<X509Certificate>emptyList(), trust.hostname, null, -1);
        }
    }

    // Each certificate of the config's certificate field that this platform can read, in the order given.
    private static List<X509Certificate> pinsFrom(String pem) throws Exception {
        List<X509Certificate> pins = new ArrayList<>();
        CertificateFactory factory = CertificateFactory.getInstance("X.509");
        for (byte[] der : Certificates.split(Certificates.fromPem(pem).der)) {
            try { pins.add((X509Certificate) factory.generateCertificate(new ByteArrayInputStream(der))); }
            catch (Exception unreadable) { }
        }
        return pins;
    }

    /**
     * The subscription address in imported text, with what that text trusts it with; null when it names none, or is
     * no TOML this reads (the import then says what is wrong with it). A link goes through DeepLinkImport. In a
     * config file or an endpoint's export the address is where TrustTunnel 1.3 writes it: subscription_url, or
     * [subscription] url, under [endpoint] or at the top. A client random auth key beside it is refused, as on the
     * desktop: the subscription could not carry the key into the config it makes.
     */
    static Offer offer(String text) throws DeepLinkImport.ParseException {
        if (DeepLinkImport.looksLikeLink(text)) return DeepLinkImport.subscription(text);
        TomlParseResult root;
        try { root = Toml.parse(text); }
        catch (RuntimeException unreadable) { return null; }
        if (root.hasErrors()) return null;
        TomlTable endpoint = root.get("endpoint") instanceof TomlTable ? (TomlTable) root.get("endpoint") : null;
        TomlTable table = endpoint == null ? root : endpoint;
        Object source = table.get(Collections.singletonList("subscription_url"));
        Object nested = table.get(Collections.singletonList("subscription"));
        if (!(source instanceof String) && nested instanceof TomlTable)
            source = ((TomlTable) nested).get(Collections.singletonList("url"));
        if (!(source instanceof String) || ((String) source).isEmpty()) return null;
        String url = (String) source;
        if (!url.startsWith("https://") || !DeepLinkImport.isSubscriptionText(url))
            throw new DeepLinkImport.ParseException(R.string.text_the_link_contains_an_invalid_subscription_address);
        Object key = table.get(Collections.singletonList("client_random_auth_key"));
        if (key != null && !"".equals(key)) throw new DeepLinkImport.ParseException(R.string.subscription_auth_key_refused);
        // Read with get() and a type test: getString would throw on a value of another type, which counts as missing.
        Object hostname = table.get(Collections.singletonList("hostname"));
        Object certificate = table.get(Collections.singletonList("certificate"));
        Object addresses = table.get(Collections.singletonList("addresses"));
        List<String> listed = new ArrayList<>();
        if (addresses instanceof String) {
            if (!((String) addresses).trim().isEmpty()) listed.add(((String) addresses).trim());
        } else if (addresses instanceof TomlArray) {
            TomlArray array = (TomlArray) addresses;
            for (int i = 0; i < array.size(); i++)
                if (array.get(i) instanceof String && !((String) array.get(i)).trim().isEmpty()) listed.add(((String) array.get(i)).trim());
        }
        return new Offer(url, new Trust(hostname instanceof String ? (String) hostname : "", String.join(", ", listed),
                certificate instanceof String ? (String) certificate : ""));
    }

    interface Connections { HttpURLConnection open(URI uri) throws IOException; }

    /**
     * Fetches the subscription and reads its document into the config it makes (previous null) or updates. Every
     * failure is a FetchException with the desktop's answer to it. Not on the main thread.
     */
    static Document load(Request request, String previous) throws FetchException {
        return load(request, previous, uri -> (HttpURLConnection) uri.toURL().openConnection(), PinnedHttps.DIRECT, TIMEOUT_MS);
    }

    static Document load(Request request, String previous, Connections connections, PinnedHttps.Dialer dialer, int timeoutMs)
            throws FetchException {
        byte[] body;
        try { body = fetch(request, connections, dialer, timeoutMs); }
        catch (FetchException known) { throw known; }
        catch (Exception network) { throw new FetchException(Failure.OFFLINE); }
        try { return apply(body, previous); }
        catch (FetchException known) { throw known; }
        catch (Exception invalid) { throw new FetchException(Failure.INVALID); }
    }

    /**
     * connections serves an ordinary fetch (the system's CAs, DNS, the platform's HTTP) and dialer a pinned one, which
     * speaks HTTP/1.1 over its own TLS (PinnedHttps) so that it can connect to an address and still name the server.
     */
    static byte[] fetch(Request request, Connections connections, PinnedHttps.Dialer dialer, int timeoutMs) throws Exception {
        URI original = address(request.source);
        // Before anything is dialed: certificates that cannot be read are never a reason to trust the system's instead.
        if (request.pinned && request.pins.isEmpty()) throw new FetchException(Failure.BAD_PIN);
        String user = original.getUserInfo();
        if (user != null && !user.contains(":")) user += ":";
        String authorization = user == null ? null : "Basic " + Base64.getEncoder().encodeToString(user.getBytes(StandardCharsets.UTF_8));
        String authority = original.getRawAuthority();
        authority = authority.substring(authority.lastIndexOf('@') + 1);
        URI uri = new URI("https://" + authority + original.getRawPath()
                + (original.getRawQuery() == null ? "" : "?" + original.getRawQuery()));
        long deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(timeoutMs);
        for (int redirects = 0; redirects <= 3; redirects++) {
            // A new connection for each hop. A redirect is judged against the address as given, never against where
            // the fetch connected to, and a pinned fetch stays pinned: it connects to the same address again.
            Reply reply = request.pinned ? PinnedHttps.get(uri, authorization, request, dialer, deadline)
                    : viaConnection(connections, uri, authorization, deadline);
            if (reply.status >= 300 && reply.status < 400) {
                if (reply.location == null) throw new FetchException(Failure.INVALID);
                URI next = resolveRedirect(uri, reply.location);
                if (!"https".equals(next.getScheme()) || next.getHost() == null || next.getRawUserInfo() != null
                        || !original.getHost().equalsIgnoreCase(next.getHost()) || port(original) != port(next))
                    throw new FetchException(Failure.INVALID);
                uri = next;
                continue;
            }
            if (reply.status != 200) throw new FetchException(statusFailure(reply.status));
            return reply.body;
        }
        throw new FetchException(Failure.INVALID);
    }

    // The desktop's statusError and its answers: a 401 is the address's credentials, a 403 the operator turning
    // updates off, a 404, 405 or 407 a server with no subscription there, and a 5xx a server that may come back.
    static Failure statusFailure(int status) {
        if (status == 401) return Failure.DENIED;
        if (status == 403 || status == 404 || status == 405 || status == 407) return Failure.NO_UPDATES;
        if (status >= 500 && status <= 599) return Failure.OFFLINE;
        return Failure.INVALID;
    }

    // One request through the platform's HTTP, with the system's CAs.
    private static Reply viaConnection(Connections connections, URI uri, String authorization, long deadline) throws IOException {
        HttpURLConnection c = connections.open(uri);
        try {
            c.setInstanceFollowRedirects(false); c.setUseCaches(false); c.setAllowUserInteraction(false);
            c.setConnectTimeout(remaining(deadline)); c.setReadTimeout(remaining(deadline));
            c.setRequestProperty("Accept", "application/json"); c.setRequestProperty("Accept-Encoding", "identity");
            if (authorization != null) c.setRequestProperty("Authorization", authorization);
            int status;
            try { status = c.getResponseCode(); }
            catch (SSLHandshakeException handshake) {
                // A certificate the system does not trust, told from a handshake the network broke.
                for (Throwable cause = handshake; cause != null; cause = cause.getCause())
                    if (cause instanceof CertificateException) throw new FetchException(Failure.UNTRUSTED);
                throw handshake;
            }
            if (status >= 300 && status < 400) return new Reply(status, c.getHeaderField("Location"), null);
            if (status != 200) return new Reply(status, null, null);
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            try (InputStream stream = c.getInputStream()) {
                byte[] block = new byte[4096];
                for (;;) {
                    c.setReadTimeout(remaining(deadline));
                    int n = stream.read(block);
                    if (n < 0) break;
                    if (bytes.size() + n > MAX_BYTES) throw new TooLarge();
                    bytes.write(block, 0, n);
                }
            }
            return new Reply(status, null, bytes.toByteArray());
        } finally { c.disconnect(); }
    }

    // URI.resolve drops the slash when the base path is empty ("https://host" resolved
    // against "v1/sub" gives "https://hostv1/sub"), so an empty path is made "/" first.
    // The base query stays: resolve gives a reference with a path no query of the
    // base's (RFC 3986 5.2.2), and one with no path, such as "?a=1", its own or the base's.
    static URI resolveRedirect(URI base, String location) throws Exception {
        String path = base.getRawPath();
        if (path != null && !path.isEmpty()) return base.resolve(location);
        return new URI(base.getScheme() + "://" + base.getRawAuthority() + "/"
                + (base.getRawQuery() == null ? "" : "?" + base.getRawQuery())).resolve(location);
    }

    static int port(URI uri) { return uri.getPort() < 0 ? 443 : uri.getPort(); }

    // The milliseconds left to the deadline, at most the whole fetch's: never 0, which a socket would take as no limit.
    static int remaining(long deadline) throws IOException {
        long ms = TimeUnit.NANOSECONDS.toMillis(deadline - System.nanoTime());
        if (ms <= 0) throw new IOException("Subscription timed out");
        return (int) Math.min(ms, TIMEOUT_MS);
    }

    /**
     * The config a document makes (previous null) or updates, as the desktop's applySubscription: the server, its
     * credentials, certificate, custom SNI and client random always; the protocol, IPv6, anti-DPI, name and DNS only
     * for a new config, so a refresh keeps what the user chose. The document's tls_profile is not read, as the
     * desktop does not read it: the config keeps its own. Refused, with the desktop's answer: a newer format, a
     * client random auth key, skip_verification, and anything else that is not a usable server (INVALID).
     */
    static Document apply(byte[] bytes, String previous) throws Exception {
        if (bytes == null || bytes.length > MAX_BYTES) throw new FetchException(Failure.INVALID);
        // A byte order mark is no JSON, as the desktop reads one.
        if (bytes.length >= 3 && (bytes[0] & 0xff) == 0xEF && (bytes[1] & 0xff) == 0xBB && (bytes[2] & 0xff) == 0xBF)
            throw new FetchException(Failure.INVALID);
        JSONObject json = new JSONObject(new String(bytes, StandardCharsets.UTF_8));
        // Before any other field: a newer format may mean something else by one.
        Object version = json.opt("version");
        if (!(version instanceof Number)) throw new FetchException(Failure.INVALID);
        double v = ((Number) version).doubleValue();
        if (v < 1 || Math.floor(v) != v) throw new FetchException(Failure.INVALID);
        if (v > MAX_VERSION) throw new FetchException(Failure.NEWER_FORMAT);
        ConfigForm.Fields f = previous == null ? new ConfigForm.Fields() : ConfigForm.read(previous);
        f.hostname = required(json, "hostname"); f.addresses = required(json, "address");
        f.username = required(json, "username"); f.password = required(json, "password");
        boolean ipv6 = flag(json, "has_ipv6", true), antiDpi = flag(json, "anti_dpi", false);
        // Never raised by a subscription: nothing would then check that the next reply came from the same server.
        if (flag(json, "skip_verification", false)) throw new FetchException(Failure.INVALID);
        String protocol = text(json, "upstream_protocol", "http2");
        if (!protocol.equals("http2") && !protocol.equals("http3")) throw new FetchException(Failure.INVALID);
        f.customSni = text(json, "custom_sni", "");
        f.clientRandom = text(json, "client_random_prefix", "");
        String certificate = text(json, "certificate", "");
        // A field with no certificate left in it is a damaged reply: taken, a refresh would clear the pin.
        if (!certificate.isEmpty() && Certificates.fromPem(certificate).der.length == 0) throw new FetchException(Failure.INVALID);
        f.certificate = certificate;
        String name = text(json, "name", f.hostname);
        List<String> servers = null;
        if (json.has("dns_upstreams")) {
            Object value = json.get("dns_upstreams");
            if (!(value instanceof JSONArray)) throw new FetchException(Failure.INVALID);
            JSONArray dns = (JSONArray) value;
            servers = new ArrayList<>();
            for (int i = 0; i < dns.length(); i++) {
                if (!(dns.get(i) instanceof String)) throw new FetchException(Failure.INVALID);
                servers.add(dns.getString(i));
            }
        }
        // No version of the format has the key yet; a server that checks one would turn the config away.
        if (!text(json, "client_random_auth_key", "").isEmpty()) throw new FetchException(Failure.NEWER_CORE);
        f.skipVerification = false;
        if (previous == null) {
            f.allowIpv6 = ipv6; f.antiDpi = antiDpi; f.protocol = protocol;
            f.dns = servers == null ? "" : String.join(", ", servers);
        }
        if (ConfigForm.problem(f) != 0) throw new FetchException(Failure.INVALID);
        String toml = ConfigForm.write(previous, f);
        if (toml == null) throw new FetchException(Failure.INVALID);
        RoutingConfig.validate(toml);
        return new Document(ConfigForm.clippedName(name), toml);
    }

    private static String required(JSONObject json, String key) throws Exception {
        String value = text(json, key, "");
        if (value.isEmpty()) throw new FetchException(Failure.INVALID);
        return value;
    }

    private static String text(JSONObject json, String key, String fallback) throws Exception {
        if (!json.has(key)) return fallback;
        Object value = json.get(key);
        if (!(value instanceof String)) throw new FetchException(Failure.INVALID);
        String text = (String) value;
        boolean certificate = key.equals("certificate");
        if (text.getBytes(StandardCharsets.UTF_8).length > (certificate ? MAX_BYTES : 8192)
                || (!certificate && text.chars().anyMatch(c -> c < 32 || c == 127)))
            throw new FetchException(Failure.INVALID);
        return text;
    }

    private static boolean flag(JSONObject json, String key, boolean fallback) throws Exception {
        if (!json.has(key)) return fallback;
        Object value = json.get(key);
        if (!(value instanceof Boolean)) throw new FetchException(Failure.INVALID);
        return (Boolean) value;
    }
}
