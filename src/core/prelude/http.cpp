// Module http: Ampify.http, GET and POST requests to the https hosts that the manifest declares, and their pages
// shown in the browser.
// Natives: src/core/natives/http.cpp. The request runs off the JavaScript thread: the native returns an id, and the
// promise resolves when dispatch.http gets the answer, on a later pump.

namespace ampify::prelude {

extern const char kHttp[];
const char kHttp[] = R"AMPIFYJS(
  const httpRequests = new Map();

  // `start` asks the kernel for a request and returns its id; the promise resolves with the answer dispatch.http gets.
  // A throw in `start` (URL refused, too many requests) rejects it. Ampify.color.fromArtwork goes through it too.
  dispatch.request = (start) => new Promise((resolve) => httpRequests.set(start(), resolve));

  // options.headers, lowercased: content-type, authorization, accept, origin. The kernel checks each one.
  const headersOf = (options) => {
    const headers = {};
    const given = (options && options.headers) || {};
    for (const name of Object.keys(given)) headers[name.toLowerCase()] = text(given[name]);
    return headers;
  };

  // A body as post takes it: a string (a form unless headers say otherwise), an object (JSON), or nothing.
  const bodyOf = (body, headers) => {
    let payload = body;
    if (payload === undefined || payload === null) {
      payload = "";
    } else if (typeof payload !== "string") {
      payload = JSON.stringify(payload);
      if (!headers["content-type"]) headers["content-type"] = "application/json";
    }
    if (payload !== "" && !headers["content-type"]) headers["content-type"] = "application/x-www-form-urlencoded";
    return payload;
  };
  const send = (method, url, body, options) => dispatch.request(() => {
    const headers = headersOf(options);
    const payload = bodyOf(body, headers);
    return native.httpSend(method, text(url), payload, JSON.stringify(headers));
  });

  // A video as an image that loops, for gifFromVideo and webpFromVideo: `start` asks the kernel for it.
  const loopFrom = (name, start) => dispatch.request(start).then((answer) => {
    if (answer.status !== 200) throw new Error("http." + name + ": " + answer.text);
    return JSON.parse(answer.text);
  });

  // Every answer is { status, text }. With options.binary, text holds one character per byte (0 to 255) instead of reading
  // the bytes as UTF-8. An answer that leads to another host is not followed: status 0, and its address in `location`, for an
  // element that declares that host too.
  Ampify.http = {
    get(url, options = {}) {
      const headers = headersOf(options);
      return dispatch.request(() => native.httpGet(text(url), JSON.stringify(headers), Boolean(options && options.binary)));
    },
    // body: a string (sent as a form, application/x-www-form-urlencoded, unless headers say otherwise) or an
    // object (sent as JSON).
    post(url, body, options = {}) {
      return dispatch.request(() => {
        const headers = headersOf(options);
        let payload = body;
        if (payload === undefined || payload === null) {
          payload = "";
        } else if (typeof payload !== "string") {
          payload = JSON.stringify(payload);
          if (!headers["content-type"]) headers["content-type"] = "application/json";
        }
        if (!headers["content-type"]) headers["content-type"] = "application/x-www-form-urlencoded";
        return native.httpPost(text(url), payload, JSON.stringify(headers), Boolean(options && options.binary));
      });
    },
    // PUT, PATCH and DELETE, under the rules of post (del is Spicetify's name; delete is a word of JavaScript).
    put: (url, body, options = {}) => send("PUT", url, body, options),
    patch: (url, body, options = {}) => send("PATCH", url, body, options),
    del: (url, options = {}) => send("DELETE", url, undefined, options),
    // A multipart/form-data POST, for an upload service. fields: { name: "text", file: { filename, type, base64 } }.
    postForm(url, fields) {
      return dispatch.request(() => {
        if (typeof fields !== "object" || fields === null) throw new TypeError("postForm expects an object of fields");
        return native.httpPostForm(text(url), JSON.stringify(fields));
      });
    },
    // A short video (MP4, such as an album's motion artwork) as a GIF that loops: { type: "image/gif", base64 }, a file
    // for postForm. options: side (pixels, 200), fps (10), seconds (the start of the video, 30 at most).
    gifFromVideo(url, options = {}) {
      return loopFrom("gifFromVideo", () => native.httpLoop(text(url), Number(options.side) || 200,
                                                            Number(options.fps) || 10, Number(options.seconds) || 30));
    },
    // The same as a WebP, lighter and in full colour: { type: "image/webp", base64 }. options: side (pixels, 200), fps
    // (the video's own pace, 30 at most), seconds (the start of the video, 60 at most), quality (0 to 100, 85).
    webpFromVideo(url, options = {}) {
      const quality = Number(options.quality ?? 85);
      return loopFrom("webpFromVideo", () => native.httpLoop(text(url), Number(options.side) || 200,
                                                             Number(options.fps) || 30, Number(options.seconds) || 60,
                                                             Number.isNaN(quality) ? 85 : quality));
    },
    // Shows the page in the user's browser, for a sign-in page. One page every 10 seconds at most; true if shown.
    open(url) {
      return native.httpOpen(text(url));
    },
  };

  dispatch.http = (payload) => {
    const answer = JSON.parse(payload);
    const resolve = httpRequests.get(answer.id);
    if (!resolve) return;
    httpRequests.delete(answer.id);
    const { status, text: content, location } = answer;
    resolve(location ? { status, text: content, location } : { status, text: content });
  };
)AMPIFYJS";

}  // namespace ampify::prelude
