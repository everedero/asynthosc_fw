/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * One octave of piano keys on a 128x64 display, drawn with CFB.
 */
#ifndef PIANO_H_
#define PIANO_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <zephyr/sys/util.h>

#define KEY_PITCH    18 /* white key spacing, outlines are shared */
#define WHITE_KEYS   7
#define KEY_BOTTOM   63
#define SHARP_HALF   5 /* sharps are 2 * 5 + 1 pixels wide */
#define SHARP_BOTTOM 38
#define PEDAL_TOP    43 /* bottom third of the screen */
#define FILL_GAP     2  /* outline + 1 white pixel around a pressed key */

/* Semitone of each white key */
static const uint8_t white_note[WHITE_KEYS] = {0, 2, 4, 5, 7, 9, 11};

/* Centre of the sharp on the right of each white key, 0 if there is none */
static const uint8_t sharp_x[WHITE_KEYS] = {
	1 * KEY_PITCH - 2, 2 * KEY_PITCH + 2, 0, 4 * KEY_PITCH - 2,
	5 * KEY_PITCH,     6 * KEY_PITCH + 2, 0,
};

/* Invert the area between two corners, both included */
static inline void piano_fill(const struct device *dev, int x0, int y0, int x1, int y1)
{
	(void)cfb_invert_area(dev, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

static inline void piano_rect(const struct device *dev, int x0, int y0, int x1, int y1)
{
	const struct cfb_position a = {x0, y0}, b = {x1, y1};

	(void)cfb_draw_rect(dev, &a, &b);
}

/*
 * Draw into a cleared framebuffer. Bit n of notes is semitone n (0 = C).
 * CFB cannot erase, so nothing is drawn underneath the sharps.
 */
static void piano_draw(const struct device *dev, uint16_t notes, bool pedal)
{
	piano_rect(dev, 0, 0, WHITE_KEYS * KEY_PITCH, KEY_BOTTOM);

	for (int i = 0; i < WHITE_KEYS; i++) {
		const int right = (i + 1) * KEY_PITCH;
		const int sharp = sharp_x[i];
		const struct cfb_position top = {right, sharp ? SHARP_BOTTOM : 0};
		const struct cfb_position bottom = {right, KEY_BOTTOM};

		(void)cfb_draw_line(dev, &top, &bottom);

		if (sharp) {
			piano_rect(dev, sharp - SHARP_HALF, 0, sharp + SHARP_HALF, SHARP_BOTTOM);
			if (notes & BIT(white_note[i] + 1)) {
				piano_fill(dev, sharp - SHARP_HALF + FILL_GAP, FILL_GAP,
					   sharp + SHARP_HALF - FILL_GAP, SHARP_BOTTOM - FILL_GAP);
			}
		}

		if (notes & BIT(white_note[i])) {
			const int left = i * KEY_PITCH;
			const int prev = i > 0 ? sharp_x[i - 1] : 0;
			const int split = SHARP_BOTTOM + FILL_GAP;

			/* Between the sharps, then full width below them */
			piano_fill(dev, (prev ? prev + SHARP_HALF : left) + FILL_GAP, FILL_GAP,
				   (sharp ? sharp - SHARP_HALF : right) - FILL_GAP, split - 1);
			piano_fill(dev, left + FILL_GAP, split, right - FILL_GAP,
				   KEY_BOTTOM - FILL_GAP);
		}
	}

	if (pedal) {
		piano_fill(dev, 0, PEDAL_TOP, 127, KEY_BOTTOM);
	}
}

#endif /* PIANO_H_ */
