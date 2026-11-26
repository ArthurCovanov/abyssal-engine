/**
 * @file    loader_image.c
 * @brief   INTERNAL: built-in RES_IMAGE loader (PNG bytes -> RGBA8 resource_image), libpng.
 *
 * @details Replaces the old resources/png.{h,c} (fopen based, header did not
 *          compile, never built). The PNG is read from the bytes given by the
 *          manager through png_set_read_fn (no file IO). Conversions (same as
 *          the old code, plus gray -> RGB): 16-bit stripped to 8, palette ->
 *          RGB, gray 1/2/4 -> 8 bits, gray -> RGB, tRNS -> alpha, opaque alpha
 *          added when missing: the result is always RGBA8. Interlaced images
 *          are handled (png_set_interlace_handling).
 *
 *          libpng reports errors with longjmp. The setjmp lives in its own
 *          function (png_decode_run) whose only state is reached through a
 *          pointer to a png_decode_state owned by the caller, so nothing it
 *          needs after a longjmp is a modified local. The output is allocated
 *          only after the header was validated (dimensions within
 *          limits->image_max_dimension, width * height * 4 without overflow
 *          and not above limits->image_max_bytes, default 256 MiB)
 *          and is recorded in the state at once: on any later libpng error
 *          the caller frees it. libpng's own structures are freed by
 *          png_destroy_read_struct on every path. libpng allocates with its
 *          own malloc (not through the manager allocator).
 *
 *          Placeholder: permanent 8x8 checkerboard, magenta (255,0,255,255) /
 *          black (0,0,0,255), one pixel per cell, computed at runtime.
 *
 * @par Français
 *          Loader RES_IMAGE intégré : PNG lu depuis la mémoire (png_set_read_fn)
 *          puis converti en RGBA8. Les erreurs libpng passent par longjmp : le
 *          setjmp est isolé dans png_decode_run, l'état vit dans une struct de
 *          l'appelant, la sortie n'est allouée qu'après validation de
 *          l'en-tête et libérée par l'appelant en cas d'erreur. Placeholder :
 *          damier 8x8 magenta / noir.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"

#include <png.h>
#include <setjmp.h>
#include <string.h>

/** Side of the placeholder checkerboard. / Côté du damier placeholder. */
#define LOADER_IMAGE_PLACEHOLDER_SIDE 8u

/** Memory cursor read by libpng. / Curseur mémoire lu par libpng. */
typedef struct png_memory_reader
{
	const unsigned char* bytes;
	size_t size;
	size_t offset;
} png_memory_reader;

/** Everything png_decode_run needs, owned by the caller (survives a longjmp). */
typedef struct png_decode_state
{
	png_memory_reader reader;
	resource_loader_ctx* ctx;
	uint32_t max_dimension;
	size_t max_bytes;       /**< Largest width * height * 4. */
	resource_image* image;  /**< Output, set as soon as allocated; freed by the caller on error. */
	size_t image_bytes;     /**< Size of the output allocation. */
	AbyssalReturnCode code; /**< Error to return after a longjmp. */
} png_decode_state;

static void png_memory_read(png_structp png, png_bytep out, size_t count)
{
	png_memory_reader* reader = (png_memory_reader*)png_get_io_ptr(png);
	if(NULL == reader || count > reader->size - reader->offset)
	{
		png_error(png, "truncated PNG data");
	}
	memcpy(out, reader->bytes + reader->offset, count);
	reader->offset += count;
}

static void png_memory_error(png_structp png, png_const_charp message)
{
	(void)message;
	png_longjmp(png, 1);
}

static void png_memory_warning(png_structp png, png_const_charp message)
{
	(void)png;
	(void)message;
}

static size_t loader_image_max_bytes(const void* user)
{
	const resource_loader_limits* limits = (const resource_loader_limits*)user;
	if(NULL == limits || 0u == limits->image_max_bytes)
	{
		return RES_IMAGE_MAX_BYTES_DEFAULT;
	}
	return limits->image_max_bytes;
}

static uint32_t loader_image_max_dimension(const void* user)
{
	const resource_loader_limits* limits = (const resource_loader_limits*)user;
	if(NULL == limits || 0u == limits->image_max_dimension)
	{
		return RES_IMAGE_MAX_DIMENSION_DEFAULT;
	}
	return limits->image_max_dimension;
}

/**
 * Allocate an image of width x height RGBA8 (header + pixels in one block).
 * Returns MEMORY_ALLOCATION_EXCEPTION on overflow or allocation failure.
 */
static AbyssalReturnCode loader_image_alloc(resource_loader_ctx* ctx, uint32_t width, uint32_t height,
	resource_image** out, size_t* total_out)
{
	resource_image* image;
	size_t pixels;
	size_t total;
	if(0u == width || 0u == height)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	if((size_t)width > ((size_t)-1) / RES_IMAGE_CHANNELS / (size_t)height)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	pixels = (size_t)width * (size_t)height * RES_IMAGE_CHANNELS;
	if(pixels > ((size_t)-1) - sizeof(resource_image))
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	total = sizeof(resource_image) + pixels;
	image = (resource_image*)resource_loader_alloc(ctx, total);
	if(NULL == image)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	image->width = width;
	image->height = height;
	image->channels = RES_IMAGE_CHANNELS;
	image->is_placeholder = 0;
	image->size = pixels;
	image->pixels = (unsigned char*)(image + 1);
	*out = image;
	*total_out = total;
	return RETURN_SUCCESS;
}

/** Ask libpng for RGBA8 whatever the stored format. */
static void png_decode_set_transforms(png_structp png, png_infop info)
{
	png_byte color_type = png_get_color_type(png, info);
	png_byte bit_depth = png_get_bit_depth(png, info);
	if(16 == bit_depth)
	{
		png_set_strip_16(png);
	}
	if(PNG_COLOR_TYPE_PALETTE == color_type)
	{
		png_set_palette_to_rgb(png);
	}
	if(PNG_COLOR_TYPE_GRAY == color_type && bit_depth < 8)
	{
		png_set_expand_gray_1_2_4_to_8(png);
	}
	if(PNG_COLOR_TYPE_GRAY == color_type || PNG_COLOR_TYPE_GRAY_ALPHA == color_type)
	{
		png_set_gray_to_rgb(png);
	}
	if(png_get_valid(png, info, PNG_INFO_tRNS))
	{
		png_set_tRNS_to_alpha(png);
	}
	else if(PNG_COLOR_TYPE_RGB == color_type || PNG_COLOR_TYPE_GRAY == color_type
		|| PNG_COLOR_TYPE_PALETTE == color_type)
	{
		png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);
	}
}

/**
 * The only function with a setjmp. Its state is *state (caller memory), so
 * a longjmp loses nothing: the caller frees state->image on error.
 */
static AbyssalReturnCode png_decode_run(png_structp png, png_infop info, png_decode_state* state)
{
	png_uint_32 width;
	png_uint_32 height;
	png_uint_32 y;
	int passes;
	int pass;
	size_t stride;
	if(setjmp(png_jmpbuf(png)))
	{
		return state->code;
	}
	png_set_read_fn(png, &(state->reader), png_memory_read);
	png_set_user_limits(png, state->max_dimension, state->max_dimension);
	png_read_info(png, info);
	width = png_get_image_width(png, info);
	height = png_get_image_height(png, info);
	if(0u == width || 0u == height || width > state->max_dimension || height > state->max_dimension)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	/* the header alone must not be able to ask for more than the byte budget (no allocation yet) */
	if((size_t)width > state->max_bytes / RES_IMAGE_CHANNELS / (size_t)height)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	png_decode_set_transforms(png, info);
	passes = png_set_interlace_handling(png);
	png_read_update_info(png, info);
	if(8 != png_get_bit_depth(png, info) || RES_IMAGE_CHANNELS != png_get_channels(png, info)
		|| (size_t)width * RES_IMAGE_CHANNELS != png_get_rowbytes(png, info))
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	state->code = loader_image_alloc(state->ctx, width, height, &(state->image), &(state->image_bytes));
	if(RETURN_SUCCESS != state->code)
	{
		return state->code;
	}
	state->code = RESOURCE_DECODE_EXCEPTION; /* any later longjmp is a decode error */
	stride = (size_t)width * RES_IMAGE_CHANNELS;
	for(pass = 0; pass < passes; pass++)
	{
		for(y = 0; y < height; y++)
		{
			png_read_row(png, state->image->pixels + (size_t)y * stride, NULL);
		}
	}
	png_read_end(png, NULL);
	return RETURN_SUCCESS;
}

static AbyssalReturnCode loader_image_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size,
	void** cpu_out)
{
	png_decode_state state;
	png_structp png;
	png_infop info;
	AbyssalReturnCode code;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(size < 8u || 0 != png_sig_cmp((png_const_bytep)bytes, 0, 8))
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	memset(&state, 0, sizeof(state));
	state.reader.bytes = (const unsigned char*)bytes;
	state.reader.size = size;
	state.ctx = ctx;
	state.max_dimension = loader_image_max_dimension(user);
	state.max_bytes = loader_image_max_bytes(user);
	state.code = RESOURCE_DECODE_EXCEPTION;
	png = png_create_read_struct(PNG_LIBPNG_VER_STRING, &state, png_memory_error, png_memory_warning);
	if(NULL == png)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	info = png_create_info_struct(png);
	if(NULL == info)
	{
		png_destroy_read_struct(&png, NULL, NULL);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	code = png_decode_run(png, info, &state);
	png_destroy_read_struct(&png, &info, NULL);
	if(RETURN_SUCCESS != code)
	{
		resource_loader_free(ctx, state.image);
		return code;
	}
	resource_loader_set_memory(ctx, state.image_bytes, 0);
	*cpu_out = state.image;
	return RETURN_SUCCESS;
}

static void loader_image_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode loader_image_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	resource_image* image = NULL;
	size_t total = 0;
	uint32_t x;
	uint32_t y;
	AbyssalReturnCode code;
	(void)user;
	if(NULL == payload_out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	code = loader_image_alloc(ctx, LOADER_IMAGE_PLACEHOLDER_SIDE, LOADER_IMAGE_PLACEHOLDER_SIDE, &image, &total);
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	for(y = 0; y < LOADER_IMAGE_PLACEHOLDER_SIDE; y++)
	{
		for(x = 0; x < LOADER_IMAGE_PLACEHOLDER_SIDE; x++)
		{
			unsigned char* pixel = image->pixels + ((size_t)y * LOADER_IMAGE_PLACEHOLDER_SIDE + x) * RES_IMAGE_CHANNELS;
			unsigned char on = (0u == ((x + y) & 1u)) ? 255u : 0u;
			pixel[0] = on;
			pixel[1] = 0u;
			pixel[2] = on;
			pixel[3] = 255u;
		}
	}
	image->is_placeholder = 1;
	resource_loader_set_memory(ctx, total, 0);
	*payload_out = image;
	return RETURN_SUCCESS;
}

void resource_loader_image(resource_loader* out, const resource_loader_limits* limits)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_IMAGE;
	out->name = "image";
	out->user = (void*)limits;
	out->user_size = (NULL != limits) ? sizeof(*limits) : 0u; /* copied by the manager at registration */
	out->decode = loader_image_decode;
	out->destroy_cpu = loader_image_destroy;
	out->destroy = loader_image_destroy;
	out->make_placeholder = loader_image_placeholder;
}
