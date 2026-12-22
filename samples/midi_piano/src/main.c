/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Show the notes received on MIDI IN on a one-octave piano keyboard.
 */

#include <errno.h>

#include <zephyr/audio/midi.h>
#include <zephyr/audio/midi1_ump.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/midi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "piano.h"

LOG_MODULE_REGISTER(midi_piano, LOG_LEVEL_INF);

#define CMD_NOTE_OFF       0x8
#define CMD_NOTE_ON        0x9
#define CMD_CONTROL_CHANGE 0xB
#define CC_SUSTAIN         64
#define CC_ALL_SOUND_OFF   120
#define CC_ALL_NOTES_OFF   123
#define SUSTAIN_ON_MIN     64

/* One bit per MIDI channel: a digital piano may send the same key on several */
static uint16_t note_channels[128];
static uint16_t sustain_channels;

static void on_midi_rx(const struct device *dev, const struct midi_ump ump, void *user_data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(user_data);

	if (UMP_MT(ump) != UMP_MT_MIDI1_CHANNEL_VOICE) {
		return;
	}

	const uint16_t channel = BIT(UMP_MIDI_CHANNEL(ump));
	const uint8_t p1 = UMP_MIDI1_P1(ump) & 0x7F;
	const uint8_t p2 = UMP_MIDI1_P2(ump) & 0x7F;
	const uint8_t cmd = UMP_MIDI_COMMAND(ump);

	if (cmd == CMD_NOTE_ON && p2 > 0) {
		note_channels[p1] |= channel;
		LOG_INF("Note %u on, velocity %u", p1, p2);
	} else if (cmd == CMD_NOTE_OFF || cmd == CMD_NOTE_ON) {
		note_channels[p1] &= ~channel;
		LOG_INF("Note %u off", p1);
	} else if (cmd == CMD_CONTROL_CHANGE && p1 == CC_SUSTAIN) {
		WRITE_BIT(sustain_channels, UMP_MIDI_CHANNEL(ump), p2 >= SUSTAIN_ON_MIN);
	} else if (cmd == CMD_CONTROL_CHANGE &&
		   (p1 == CC_ALL_SOUND_OFF || p1 == CC_ALL_NOTES_OFF)) {
		for (size_t i = 0; i < ARRAY_SIZE(note_channels); i++) {
			note_channels[i] &= ~channel;
		}
	}
}

static const struct midi_ops rx_ops = {
	.rx_packet_cb = on_midi_rx,
};

/* Held keys with the octave dropped, bit 0 = C */
static uint16_t held_notes(void)
{
	uint16_t notes = 0;

	for (size_t i = 0; i < ARRAY_SIZE(note_channels); i++) {
		if (note_channels[i] != 0) {
			notes |= BIT(i % 12);
		}
	}
	return notes;
}

static int redraw(const struct device *display, uint16_t notes, bool pedal)
{
	int ret = cfb_framebuffer_clear(display, false);

	if (ret < 0) {
		return ret;
	}
	piano_draw(display, notes, pedal);
	return cfb_framebuffer_finalize(display);
}

static int display_init(const struct device *display)
{
	int ret;

	if (!device_is_ready(display)) {
		return -ENODEV;
	}
	ret = display_set_pixel_format(display, PIXEL_FORMAT_MONO01);
	if (ret < 0) {
		return ret;
	}
	ret = cfb_framebuffer_init(display);
	if (ret < 0) {
		return ret;
	}
	/* Black ink on a lit background */
	ret = cfb_framebuffer_invert(display);
	if (ret < 0) {
		return ret;
	}
	ret = redraw(display, 0, false);
	if (ret < 0) {
		return ret;
	}
	return display_blanking_off(display);
}

int main(void)
{
	const struct device *midi = DEVICE_DT_GET(DT_NODELABEL(midi0));
	const struct device *display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	uint16_t shown_notes = 0;
	bool shown_pedal = false;
	uint32_t overruns = 0;
	int ret;

	ret = display_init(display);
	if (ret < 0) {
		LOG_ERR("Display init failed: %d", ret);
		return ret;
	}
	if (!device_is_ready(midi)) {
		LOG_ERR("MIDI device not ready");
		return -ENODEV;
	}
	ret = midi_set_ops(midi, &rx_ops, NULL);
	if (ret < 0) {
		LOG_ERR("midi_set_ops failed: %d", ret);
		return ret;
	}
	LOG_INF("MIDI piano started");

	while (true) {
		struct midi_stats stats;

		/* Handle everything already received before drawing */
		(void)midi_process(midi, K_FOREVER);
		while (midi_process(midi, K_NO_WAIT) == 0) {
		}

		const uint16_t notes = held_notes();
		const bool pedal = sustain_channels != 0;

		if (notes == shown_notes && pedal == shown_pedal) {
			continue;
		}
		if (pedal != shown_pedal) {
			LOG_INF("Pedal %s", pedal ? "down" : "up");
		}
		shown_notes = notes;
		shown_pedal = pedal;

		ret = redraw(display, notes, pedal);
		if (ret < 0) {
			LOG_ERR("Redraw failed: %d", ret);
		}
		if (midi_get_stats(midi, &stats) == 0 && stats.rx_overruns != overruns) {
			overruns = stats.rx_overruns;
			LOG_WRN("%u MIDI bytes lost", overruns);
		}
	}

	return 0;
}
