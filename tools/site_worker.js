// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 Rodrigo Caffo
// The site is static files (wrangler.jsonc). This script answers only for Dosage's web fonts (run_worker_first):
// their licence asks for reasonable steps against their being downloaded and reused, so a font goes to the site's
// own pages and to nobody who asks for the file by its address. A browser without Sec-Fetch headers is judged by
// its Referer; one that sends neither draws the pages in Barlow.
export default {
  async fetch(request, env) {
    const site = request.headers.get("Sec-Fetch-Site");
    const own = site !== null
      ? site === "same-origin" && request.headers.get("Sec-Fetch-Dest") === "font"
      : (request.headers.get("Referer") || "").startsWith(new URL(request.url).origin + "/");
    return own ? env.ASSETS.fetch(request) : new Response("Forbidden\n", { status: 403 });
  },
};
