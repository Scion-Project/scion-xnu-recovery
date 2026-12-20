/* SPDX-License-Identifier: MIT-0 */
/*
 * The CI previews: every page of the recovery's UI, drawn by the same code the phone runs, at the S9's panel size
 * (1440x2960), written as PNGs. Host only (zlib for the PNG's deflate).
 * Usage: render_pages OUTDIR [WIDTH HEIGHT] [--half]      (--half: also OUTDIR/half/, half size, for the README)
 */
#include "../ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

static uint8_t *slurp(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		exit(1);
	}
	fseek(f, 0, SEEK_END);
	*len = (size_t)ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *b = malloc(*len);
	if (fread(b, 1, *len, f) != *len) {
		exit(1);
	}
	fclose(f);
	return b;
}

static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len)
{
	uint8_t h[8];
	be32(h, len);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (len) fwrite(data, 1, len, f);
	uint32_t crc = (uint32_t)crc32(0, (const Bytef *)type, 4);
	if (len) crc = (uint32_t)crc32(crc, data, len);      /* crc32(crc, NULL, 0) is 0 in zlib, not crc */
	be32(h, crc);
	fwrite(h, 1, 4, f);
}

static void png(const char *path, const uint32_t *px, int w, int h, int stride)
{
	size_t raw_len = (size_t)h * (size_t)(w * 3 + 1);
	uint8_t *raw = malloc(raw_len), *z;
	for (int y = 0; y < h; y++) {
		uint8_t *r = raw + (size_t)y * (size_t)(w * 3 + 1);
		r[0] = 0;
		for (int x = 0; x < w; x++) {
			uint32_t p = px[(size_t)y * (size_t)stride + (size_t)x];
			r[1 + 3 * x] = (uint8_t)(p >> 16);
			r[2 + 3 * x] = (uint8_t)(p >> 8);
			r[3 + 3 * x] = (uint8_t)p;
		}
	}
	uLongf zl = compressBound(raw_len);
	z = malloc(zl);
	compress2(z, &zl, raw, raw_len, 9);
	FILE *f = fopen(path, "wb");
	if (!f) {
		perror(path);
		exit(1);
	}
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	uint8_t ihdr[13];
	be32(ihdr, (uint32_t)w);
	be32(ihdr + 4, (uint32_t)h);
	ihdr[8] = 8;
	ihdr[9] = 2;            /* RGB */
	ihdr[10] = ihdr[11] = ihdr[12] = 0;
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IDAT", z, (uint32_t)zl);
	chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(raw);
	free(z);
}

static void half(const char *path, const uint32_t *px, int w, int h)
{
	int hw = w / 2, hh = h / 2;
	uint32_t *o = malloc(sizeof(uint32_t) * (size_t)hw * (size_t)hh);
	for (int y = 0; y < hh; y++) {
		for (int x = 0; x < hw; x++) {
			const uint32_t *a = px + (size_t)(2 * y) * (size_t)w + (size_t)(2 * x), *b = a + w;
			uint32_t r = 0, g = 0, bl = 0;
			uint32_t q[4] = { a[0], a[1], b[0], b[1] };
			for (int i = 0; i < 4; i++) {
				r += q[i] >> 16 & 255;
				g += q[i] >> 8 & 255;
				bl += q[i] & 255;
			}
			o[(size_t)y * (size_t)hw + (size_t)x] = 0xff000000u | (r / 4) << 16 | (g / 4) << 8 | bl / 4;
		}
	}
	png(path, o, hw, hh, hw);
	free(o);
}

static void common(struct ui_state *s)
{
	ui_init(s);
	snprintf(s->device, sizeof(s->device), "Galaxy S9 · SM-G960F");
	snprintf(s->version, sizeof(s->version), "v0.1 · MIT-0");
	s->battery = 82;
	snprintf(s->wifi, sizeof(s->wifi), "Workshop");
	s->wifi_bars = 3;
	snprintf(s->wifi_detail, sizeof(s->wifi_detail), "Connected · WPA2 · 192.168.1.47");
	snprintf(s->url, sizeof(s->url), "http://192.168.1.10:8080/s9/current/");
	s->t = 0.35f;
}

static void manifest(struct ui_state *s)
{
	s->have_manifest = 1;
	snprintf(s->m_name, sizeof(s->m_name), "T32-1219-gpu-fence");
	snprintf(s->m_boot, sizeof(s->m_boot), "9f2c4b7e01d35a88c6e2f4b19a07d3c5e8b2f61a94c0d7e3b5a8f2c6d1e04a1a");
	snprintf(s->m_root, sizeof(s->m_root), "51b0e93c7a2d4f186b5ce0a937d2f4816ac0b5e2d93f7a1c4e8b6d2f0a5977c2");
	snprintf(s->m_sk, sizeof(s->m_sk), "a1b2c3d4e5");
	snprintf(s->m_xnu, sizeof(s->m_xnu), "9e8f7a6b5c");
	snprintf(s->m_note, sizeof(s->m_note), "GPU fences; SpringBoard up in 41 s");
	snprintf(s->m_size, sizeof(s->m_size), "BOOT 44 MiB · root 150 chunks (9.4 GiB)");
	s->m_has_root = 1;
}

static void steps(struct ui_state *s, int upto, int failed)
{
	static const char *t[6][2] = {
		{ "MANIFEST fetched and parsed", "T32-1219-gpu-fence" },
		{ "boot.img matches boot_sha256", "44.0 MiB · 9f2c4b7e…5e04a1a0" },
		{ "root.chunks matches the identity", "150 chunks · 51b0e93c…0a5977c2" },
		{ "Root chunks written and read back", "" },
		{ "USERDATA verified", "every chunk re-hashed from the phone" },
		{ "BOOT written and read back", "" },
	};
	s->nsteps = 6;
	for (int i = 0; i < 6; i++) {
		snprintf(s->steps[i].title, sizeof(s->steps[i].title), "%s", t[i][0]);
		snprintf(s->steps[i].detail, sizeof(s->steps[i].detail), "%s", i < upto ? t[i][1] : "");
		s->steps[i].st = i < upto ? ST_DONE : i == upto ? (failed ? ST_FAILED : ST_ACTIVE) : ST_PENDING;
	}
}

int main(int argc, char **argv)
{
	const char *out = argc > 1 ? argv[1] : "previews";
	int W = argc > 3 ? atoi(argv[2]) : 1440, H = argc > 3 ? atoi(argv[3]) : 2960;
	int want_half = argc > 1 && strcmp(argv[argc - 1], "--half") == 0;
	size_t l1, l2;
	uint8_t *r = slurp("fonts/Inter-Regular.ttf", &l1), *sb = slurp("fonts/Inter-SemiBold.ttf", &l2);
	struct ui_fonts f = { font_open(r, l1), font_open(sb, l2) };
	uint32_t *px = calloc((size_t)W * (size_t)H, 4);
	struct canvas c;
	static struct ui_state s;
	char path[512];

	mkdir(out, 0755);
	snprintf(path, sizeof(path), "%s/half", out);
	if (want_half) mkdir(path, 0755);
	canvas_init(&c, px, W, H, W);

	for (int page = 0; page < 13; page++) {
		const char *name = NULL;
		common(&s);
		switch (page) {
		case 0:
			name = "01-home";
			s.page = PG_HOME;
			s.focus = 0;
			break;
		case 1:
			name = "02-install-wifi";
			s.page = PG_WIFI;
			manifest(&s);
			s.focus = 3;
			break;
		case 2:
			name = "03-wifi-networks";
			s.page = PG_NETWORKS;
			s.scanning = 1;
			s.focus = 2;
			{
				struct ui_network n[] = { { "Workshop", 3, 1, 1 }, { "Workshop-5G", 3, 1, 1 }, { "Kitchen", 2, 1, 1 },
					{ "OfficeNet (802.1X)", 2, 1, 0 }, { "Guest", 1, 0, 1 }, { "NewRouter-WPA3", 1, 1, 0 } };
				memcpy(s.nets, n, sizeof(n));
				s.nnets = 6;
			}
			break;
		case 3:
			name = "04-wifi-passphrase";
			s.page = PG_KEYBOARD;
			s.kb_secret = 1;
			snprintf(s.kb_title, sizeof(s.kb_title), "Join Kitchen");
			snprintf(s.kb_text, sizeof(s.kb_text), "correcthorseb");
			s.focus = 14;
			break;
		case 4:
			name = "05-install-usb";
			s.page = PG_USB;
			s.usb_host = 1;
			snprintf(s.usb_status, sizeof(s.usb_status), "Host connected · sxr-usb 1");
			snprintf(s.usb_last, sizeof(s.usb_last), "chunk 37: sha256 ok, written, read back");
			s.focus = 0;
			break;
		case 5:
			name = "06-backup-restore";
			s.page = PG_BACKUP;
			snprintf(s.root_identity, sizeof(s.root_identity), "51b0e93c7a2d4f186b5ce0a937d2f4816ac0b5e2d93f7a1c4e8b6d2f0a5977c2");
			snprintf(s.root_detail, sizeof(s.root_detail), "54.6 GiB · root 150 chunks of 64 MiB");
			s.focus = 1;
			break;
		case 6:
			name = "07-logs";
			s.page = PG_LOGS;
			{
				struct ui_log l[] = {
					{ "00:00.412", "scion-xnu-recovery v0.1: init up (pid 1)", 0 },
					{ "00:00.430", "devfs mounted; root md0 is the ramdisk", 0 },
					{ "00:00.901", "partition table: 25 entries, EFS and RADIO found", 1 },
					{ "00:01.220", "panel 1440x2960, touch and keys found", 0 },
					{ "00:04.810", "Wi-Fi: Workshop, 4-way handshake ok", 1 },
					{ "00:05.102", "DHCP: 192.168.1.47/24 via 192.168.1.1", 1 },
					{ "00:06.330", "MANIFEST T32-1219-gpu-fence parsed", 1 },
					{ "00:09.774", "boot.img: sha256 matches boot_sha256", 1 },
					{ "00:10.051", "root.chunks: identity matches", 1 },
					{ "00:10.210", "USERDATA: 138 of 150 chunks already right", 0 },
					{ "00:11.904", "chunk 3: fetched, sha256 ok", 0 },
					{ "00:12.317", "chunk 3: written, read back ok", 1 },
					{ "00:41.006", "Kitchen: WPA3-only network refused", 2 },
					{ "01:02.550", "chunk 91: server sent a short range", 3 },
					{ "01:02.551", "  nothing after chunk 90 written; BOOT unchanged", 0 },
				};
				memcpy(s.logs, l, sizeof(l));
				s.nlogs = 15;
			}
			s.focus = 1;
			break;
		case 7:
			name = "08-reboot";
			s.page = PG_REBOOT;
			s.focus = 1;
			break;
		case 8:
			name = "09-confirm-install";
			s.page = PG_WIFI;
			manifest(&s);
			s.dialog = 1;
			s.focus = 0;
			snprintf(s.d_title, sizeof(s.d_title), "Install T32-1219?");
			snprintf(s.d_body[0], sizeof(s.d_body[0]), "• USERDATA: the 12 chunks that differ");
			snprintf(s.d_body[1], sizeof(s.d_body[1]), "• BOOT: 44 MiB, sha256 9f2c4b7e…5e04a1a0");
			snprintf(s.d_body[2], sizeof(s.d_body[2]), "Nothing else is written. Nothing is wiped.");
			s.d_lines = 3;
			snprintf(s.d_yes, sizeof(s.d_yes), "Install");
			break;
		case 9:
			name = "10-progress";
			s.page = PG_PROGRESS;
			snprintf(s.p_title, sizeof(s.p_title), "T32-1219-gpu-fence");
			s.p_frac = 0.47f;
			snprintf(s.p_bytes, sizeof(s.p_bytes), "4.4 of 9.4 GiB");
			steps(&s, 3, 0);
			snprintf(s.steps[3].detail, sizeof(s.steps[3].detail), "chunk 71 of 150 · sha256 ok, writing · 63 already right");
			snprintf(s.p_sub, sizeof(s.p_sub), "Each chunk: fetched, hashed, written, read back, compared.");
			break;
		case 10:
			name = "11-done";
			s.page = PG_PROGRESS;
			snprintf(s.p_title, sizeof(s.p_title), "T32-1219-gpu-fence");
			s.p_frac = 1;
			s.p_done = 1;
			steps(&s, 6, 0);
			snprintf(s.steps[3].detail, sizeof(s.steps[3].detail), "12 written · 138 already right");
			snprintf(s.steps[5].detail, sizeof(s.steps[5].detail), "read back: 9f2c4b7e…5e04a1a0");
			snprintf(s.p_sub, sizeof(s.p_sub), "Protected partitions: the same hashes as before.");
			break;
		case 11:
			name = "12-stopped";
			s.page = PG_PROGRESS;
			snprintf(s.p_title, sizeof(s.p_title), "T32-1219-gpu-fence");
			s.p_frac = 0.61f;
			s.p_failed = 1;
			steps(&s, 3, 1);
			snprintf(s.steps[3].detail, sizeof(s.steps[3].detail), "chunk 91: the server sent a short range");
			snprintf(s.p_error, sizeof(s.p_error), "root.img chunk 91 came back short");
			snprintf(s.p_sub, sizeof(s.p_sub), "Chunks 0-90 written and verified; BOOT unchanged. No wipe.");
			break;
		case 12:
			name = "13-confirm-download";
			s.page = PG_REBOOT;
			s.dialog = 1;
			s.d_danger = 1;
			snprintf(s.d_title, sizeof(s.d_title), "Download mode?");
			snprintf(s.d_body[0], sizeof(s.d_body[0]), "Samsung's download mode takes a cable flash.");
			snprintf(s.d_body[1], sizeof(s.d_body[1]), "Hold Volume Down + Power to leave it.");
			s.d_lines = 2;
			snprintf(s.d_yes, sizeof(s.d_yes), "Reboot");
			break;
		}
		canvas_noclip(&c);
		ui_draw(&c, &f, &s);
		snprintf(path, sizeof(path), "%s/%s.png", out, name);
		png(path, px, W, H, W);
		if (want_half) {
			snprintf(path, sizeof(path), "%s/half/%s.png", out, name);
			half(path, px, W, H);
		}
		printf("%s (%d targets)\n", name, s.ntargets);
	}
	return 0;
}
