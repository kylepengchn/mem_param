#include <string.h>
#include <stdlib.h>
#include "fal.h"
#include "crc32.h"
#include "mem_param.h"

#define DBG_TAG "bsp.pmsm_motor"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>

#ifndef ITEM_NUM
#define ITEM_NUM(items) sizeof(items) / sizeof(items[0])
#endif

#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

#define DATABASE_A_PART "db_a"
#define DATABASE_B_PART "db_b"

/* memory param structure
 * -----------------------------------------------------------------
 * magic
 * -----------------------------------------------------------------
 *          |-------|
 *          | magic |
 *          |-------|
 *          | crc32 |
 * block0:  |-------|
 *          | data  |
 *          | ...   |
 *          |-------|
 *          | writed|
 *          |-------|
 * -----------------------------------------------------------------
 * ...
 * -----------------------------------------------------------------
 */

#define MEM_AREA_MAGIC (0x5aa55aa5)
#define MEM_PARAM_WORDS (40)

struct area_info
{
    uint32_t block_words;
    uint32_t block_nums;
};
typedef struct area_info *area_info_t;

struct mem_area
{
    const struct fal_partition *part;
    struct area_info info;
};
typedef struct mem_area *mem_area_t;

struct param_pos
{
    mem_area_t area;
    int index;
};
typedef struct param_pos *param_pos_t;

struct mem_param
{
    struct param_pos write;
    struct param_pos read;
};

static struct mem_area area_apple;
static struct mem_area area_banana;
static struct mem_param param;
static uint8_t mem_param_init_flg = 0;

static void mem_area_get_info(area_info_t info, uint32_t area_size, uint32_t words)
{
    uint32_t block_words;
    uint32_t block_nums;

    block_words = 2 + words + RT_ALIGN(words, 32) / 32;
    block_nums = area_size / (block_words * 4);
    while (((1 + (block_nums * block_words)) * 4) > area_size)
    {
        if (block_nums)
        {
            block_nums -= 1;
        }
        else
        {
            break;
        }
    }

    info->block_words = block_words;
    info->block_nums = block_nums;
}

static int get_write_index(mem_area_t area)
{
    uint32_t i;
    uint32_t magic;

    for (i = 0; i < area->info.block_nums; i++)
    {
        magic = 0xFFFFFFFF;
        fal_partition_read(area->part, (1 + (i * area->info.block_words)) * 4, (uint8_t *)&magic, 4);
        if (magic == 0xFFFFFFFF)
        {
            return i;
        }
    }

    return (i > area->info.block_nums) ? area->info.block_nums : i;
}

static int get_read_index(mem_area_t area)
{
    int i;
    int r_idx;
    uint32_t magic;
    uint32_t crc32;

    r_idx = get_write_index(area) - 1;
    if (r_idx < 0)
    {
        return r_idx;
    }

    for (i = r_idx; i >= 0; i--)
    {
        magic = 0xFFFFFFFF;
        fal_partition_read(area->part, (1 + (i * area->info.block_words)) * 4, (uint8_t *)&magic, 4);
        if (magic == MEM_AREA_MAGIC)
        {
            crc32 = 0xFFFFFFFF;
            fal_partition_read(area->part, (1 + (i * area->info.block_words) + 1) * 4, (uint8_t *)&crc32, 4);
            if (area->info.block_words > 2)
            {
                uint32_t words = area->info.block_words - 2;
                uint32_t data[words];
                fal_partition_read(area->part, (1 + (i * area->info.block_words) + 2) * 4, (uint8_t *)&data[0], words * 4);
                if (crc32_cal((uint8_t *)&data[0], words * 4) == crc32)
                {
                    break;
                }
            }
            else
            {
                break;
            }
        }
    }

    return i;
}

static uint8_t mem_area_is_init(mem_area_t area)
{
    uint32_t magic;

    magic = 0xFFFFFFFF;
    fal_partition_read(area->part, 0, (uint8_t *)&magic, 4);

    return (magic == MEM_AREA_MAGIC) ? 1 : 0;
}

static int mem_area_rebuild(mem_area_t area)
{
    uint32_t magic;

    fal_partition_erase_all(area->part);
    magic = MEM_AREA_MAGIC;
    fal_partition_write(area->part, 0, (uint8_t *)&magic, 4);
    magic = 0xFFFFFFFF;
    fal_partition_read(area->part, 0, (uint8_t *)&magic, 4);
    if (magic != MEM_AREA_MAGIC)
    {
        return -kMemParamRebuildFailed;
    }

    return kMemParamNoneError;
}

static void mem_param_set(mem_area_t w_area, int w_idx, mem_area_t r_area, int r_idx)
{
    param.write.area = w_area;
    param.write.index = w_idx;
    param.read.area = r_area;
    param.read.index = r_idx;
}

/*----------------------------------------------------------------------------*/
static void apple_uninit_banana_uninit(void)
{
    mem_area_rebuild(&area_apple);

    mem_param_set(&area_apple, 0,
                  &area_apple, -1);
}

static void apple_init_banana_uninit(void)
{
    int apple_w_idx = get_write_index(&area_apple);
    int apple_r_idx = get_read_index(&area_apple);

    if (apple_w_idx >= area_apple.info.block_nums)
    {
        mem_area_rebuild(&area_banana);

        mem_param_set(&area_banana, 0,
                      &area_apple, apple_r_idx);
    }
    else
    {
        mem_param_set(&area_apple, apple_w_idx,
                      &area_apple, apple_r_idx);
    }
}

static void apple_uninit_banana_init(void)
{
    int banana_w_idx = get_write_index(&area_banana);
    int banana_r_idx = get_read_index(&area_banana);

    if (banana_w_idx >= area_banana.info.block_nums)
    {
        mem_area_rebuild(&area_apple);

        mem_param_set(&area_apple, 0,
                      &area_banana, banana_r_idx);
    }
    else
    {
        mem_param_set(&area_banana, banana_w_idx,
                      &area_banana, banana_r_idx);
    }
}

static void apple_init_banana_init(void)
{
    int apple_w_idx = get_write_index(&area_apple);
    int apple_r_idx = get_read_index(&area_apple);
    int banana_w_idx = get_write_index(&area_banana);
    int banana_r_idx = get_read_index(&area_banana);

    /* ①A区无写记录 */
    if (apple_w_idx <= 0)
    {
        if (banana_w_idx <= 0)
        {
            mem_param_set(&area_apple, 0,
                          &area_apple, -1);
        }
        else if (banana_w_idx >= area_banana.info.block_nums)
        {
            mem_param_set(&area_apple, 0,
                          &area_banana, banana_r_idx);
        }
        else
        {
            mem_param_set(&area_banana, banana_w_idx,
                          &area_banana, banana_r_idx);
        }
    }
    /* ②A区已写满 */
    else if (apple_w_idx >= area_apple.info.block_nums)
    {
        /* B区无写记录 */
        if (banana_w_idx <= 0)
        {
            mem_param_set(&area_banana, 0,
                          &area_apple, apple_r_idx);
        }
        /* !!!B区已写满 */
        else if (banana_w_idx >= area_banana.info.block_nums)
        {
            if ((apple_r_idx >= 0) && (banana_r_idx < 0))
            {
                mem_area_rebuild(&area_banana);

                mem_param_set(&area_banana, 0,
                              &area_apple, apple_r_idx);
            }
            else if ((apple_r_idx < 0) && (banana_r_idx >= 0))
            {
                mem_area_rebuild(&area_apple);

                mem_param_set(&area_apple, 0,
                              &area_banana, banana_r_idx);
            }
            else if ((apple_r_idx < 0) && (banana_r_idx < 0))
            {
                if (!(rand() & 0x1))
                {
                    mem_area_rebuild(&area_banana);

                    mem_param_set(&area_banana, 0,
                                  &area_apple, -1);
                }
                else
                {
                    mem_area_rebuild(&area_apple);

                    mem_param_set(&area_apple, 0,
                                  &area_banana, -1);
                }
            }
            else /* (apple_r_idx >= 0) && (banana_r_idx >= 0) */
            {
                if (area_apple.info.block_nums > area_banana.info.block_nums)
                {
                    mem_area_rebuild(&area_apple);

                    mem_param_set(&area_apple, 0,
                                  &area_banana, banana_r_idx);
                }
                else if (area_apple.info.block_nums < area_banana.info.block_nums)
                {
                    mem_area_rebuild(&area_banana);

                    mem_param_set(&area_banana, 0,
                                  &area_apple, apple_r_idx);
                }
                else /* A区记忆块数量等于B区 */
                {
                    if (apple_r_idx < banana_r_idx)
                    {
                        mem_area_rebuild(&area_apple);

                        mem_param_set(&area_apple, 0,
                                      &area_banana, banana_r_idx);
                    }
                    else if (apple_r_idx > banana_r_idx)
                    {
                        mem_area_rebuild(&area_banana);

                        mem_param_set(&area_banana, 0,
                                      &area_apple, apple_r_idx);
                    }
                    else
                    {
                        if (!(rand() & 0x1))
                        {
                            mem_area_rebuild(&area_banana);

                            mem_param_set(&area_banana, 0,
                                          &area_apple, apple_r_idx);
                        }
                        else
                        {
                            mem_area_rebuild(&area_apple);

                            mem_param_set(&area_apple, 0,
                                          &area_banana, banana_r_idx);
                        }
                    }
                }
            }
        }
        /* B区在写状态 */
        else
        {
            if (banana_r_idx >= 0)
            {
                mem_param_set(&area_banana, banana_w_idx,
                              &area_banana, banana_r_idx);
            }
            else
            {
                mem_param_set(&area_banana, banana_w_idx,
                              &area_apple, apple_r_idx);
            }
        }
    }
    /* ③A区在写状态 */
    else
    {
        /* B区无写记录 */
        if (banana_w_idx <= 0)
        {
            mem_param_set(&area_apple, apple_w_idx,
                          &area_apple, apple_r_idx);
        }
        /* B区已写满 */
        else if (banana_w_idx >= area_banana.info.block_nums)
        {
            mem_param_set(&area_apple, apple_w_idx,
                          &area_apple, apple_r_idx);
        }
        /* !!!B区在写状态 */
        else
        {
            if ((apple_r_idx >= 0) && (banana_r_idx < 0))
            {
                mem_area_rebuild(&area_banana);

                mem_param_set(&area_apple, apple_w_idx,
                              &area_apple, apple_r_idx);
            }
            else if ((apple_r_idx < 0) && (banana_r_idx >= 0))
            {
                mem_area_rebuild(&area_apple);

                mem_param_set(&area_banana, banana_w_idx,
                              &area_banana, banana_r_idx);
            }
            else if ((apple_r_idx < 0) && (banana_r_idx < 0))
            {
                if (!(rand() & 0x1))
                {
                    mem_area_rebuild(&area_banana);

                    mem_param_set(&area_apple, apple_w_idx,
                                  &area_apple, -1);
                }
                else
                {
                    mem_area_rebuild(&area_apple);

                    mem_param_set(&area_banana, banana_w_idx,
                                  &area_banana, -1);
                }
            }
            else /* (apple_r_idx >= 0) && (banana_r_idx >= 0) */
            {
                if (area_apple.info.block_nums > area_banana.info.block_nums)
                {
                    mem_area_rebuild(&area_apple);

                    mem_param_set(&area_banana, banana_w_idx,
                                  &area_banana, banana_r_idx);
                }
                else if (area_apple.info.block_nums < area_banana.info.block_nums)
                {
                    mem_area_rebuild(&area_banana);

                    mem_param_set(&area_apple, apple_w_idx,
                                  &area_apple, apple_r_idx);
                }
                else /* A区记忆块数量等于B区 */
                {
                    if (apple_w_idx < banana_w_idx)
                    {
                        mem_area_rebuild(&area_banana);

                        mem_param_set(&area_apple, apple_w_idx,
                                      &area_apple, apple_r_idx);
                    }
                    else if (apple_w_idx > banana_w_idx)
                    {
                        mem_area_rebuild(&area_apple);

                        mem_param_set(&area_banana, banana_w_idx,
                                      &area_banana, banana_r_idx);
                    }
                    else
                    {
                        if (apple_r_idx < banana_r_idx)
                        {
                            mem_area_rebuild(&area_apple);

                            mem_param_set(&area_banana, banana_w_idx,
                                          &area_banana, banana_r_idx);
                        }
                        else if (apple_r_idx > banana_r_idx)
                        {
                            mem_area_rebuild(&area_banana);

                            mem_param_set(&area_apple, apple_w_idx,
                                          &area_apple, apple_r_idx);
                        }
                        else
                        {
                            if (!(rand() & 0x1))
                            {
                                mem_area_rebuild(&area_banana);

                                mem_param_set(&area_apple, apple_w_idx,
                                              &area_apple, apple_r_idx);
                            }
                            else
                            {
                                mem_area_rebuild(&area_apple);

                                mem_param_set(&area_banana, banana_w_idx,
                                              &area_banana, banana_r_idx);
                            }
                        }
                    }
                }
            }
        }
    }
}

/*----------------------------------------------------------------------------*/
int mem_param_init(void)
{
    uint8_t apple_init, banana_init;

    mem_param_init_flg = 0;

    memset(&area_apple, 0, sizeof(area_apple));
    memset(&area_banana, 0, sizeof(area_banana));
    memset(&param, 0, sizeof(param));

    if ((area_apple.part = fal_partition_find(DATABASE_A_PART)) == NULL)
    {
        LOG_E("partition (%s) find error!", DATABASE_A_PART);
        return -kMemParamUninitialized;
    }

    if ((area_banana.part = fal_partition_find(DATABASE_B_PART)) == NULL)
    {
        LOG_E("partition (%s) find error!", DATABASE_B_PART);
        return -kMemParamUninitialized;
    }

    mem_area_get_info(&area_apple.info, area_apple.part->len, MEM_PARAM_WORDS);
    mem_area_get_info(&area_banana.info, area_banana.part->len, MEM_PARAM_WORDS);

    apple_init = mem_area_is_init(&area_apple);
    banana_init = mem_area_is_init(&area_banana);
    if (!apple_init && !banana_init)
    {
        apple_uninit_banana_uninit();
    }
    else if (apple_init && !banana_init)
    {
        apple_init_banana_uninit();
    }
    else if (!apple_init && banana_init)
    {
        apple_uninit_banana_init();
    }
    else
    {
        apple_init_banana_init();
    }

    mem_param_init_flg = 1;

    return kMemParamNoneError;
}

uint16_t mem_param_get_words(void)
{
    return MEM_PARAM_WORDS;
}

int mem_param_write(uint16_t offset, const uint32_t *data, uint16_t words)
{
    if (!mem_param_init_flg)
    {
        return -kMemParamUninitialized;
    }

    if (offset >= MEM_PARAM_WORDS)
    {
        return -kMemParamWriteOffsetUnvalid;
    }
    words = MIN(words, MEM_PARAM_WORDS - offset);

    if (!param.write.area || (param.write.index < 0) ||
        (param.write.index >= param.write.area->info.block_nums))
    {
        return -kMemParamWriteAreaUnvalid;
    }

    if ((param.write.index + 1) >= param.write.area->info.block_nums)
    {
        if (param.write.area == &area_apple)
        {
            if (mem_area_is_init(&area_banana))
            {
                int banana_w_idx = get_write_index(&area_banana);
                if (banana_w_idx != 0)
                {
                    mem_area_rebuild(&area_banana);
                }
            }
            else
            {
                mem_area_rebuild(&area_banana);
            }
        }
        else
        {
            if (mem_area_is_init(&area_apple))
            {
                int apple_w_idx = get_write_index(&area_apple);
                if (apple_w_idx != 0)
                {
                    mem_area_rebuild(&area_apple);
                }
            }
            else
            {
                mem_area_rebuild(&area_apple);
            }
        }
    }

    {
        /* check if the value is same */
        uint32_t tmp[words];
        if (mem_param_read(offset, tmp, words) == words)
        {
            if (memcmp(tmp, data, words * 4) == 0)
            {
                return words;
            }
        }
    }

    {
        uint16_t i;
        uint32_t tmp[2 + MEM_PARAM_WORDS + RT_ALIGN(MEM_PARAM_WORDS, 32) / 32];
        memset((uint8_t *)&tmp[0], 0xff, sizeof(tmp));
        if (param.read.area && (param.read.index >= 0) &&
            (param.read.index < param.read.area->info.block_nums))
        {
            fal_partition_read(param.read.area->part,
                               (1 + (param.read.index * param.read.area->info.block_words)) * 4,
                               (uint8_t *)&tmp[0],
                               sizeof(tmp));
        }

        tmp[0] = MEM_AREA_MAGIC;
        memcpy(&tmp[2 + offset], data, words * 4);
        for (i = 0; i < words; i++)
        {
            tmp[2 + MEM_PARAM_WORDS + ((offset + i) / 32)] &= ~(0x1 << ((offset + i) % 32));
        }
        tmp[1] = crc32_cal((uint8_t *)&tmp[2], (ITEM_NUM(tmp) - 2) * 4);

        int ret = fal_partition_write(param.write.area->part,
                                      (1 + (param.write.index * param.write.area->info.block_words)) * 4,
                                      (uint8_t *)&tmp[0],
                                      sizeof(tmp));
        if (ret < 0)
        {
            return -kMemParamWriteFailed;
        }
    }

    if ((param.write.index + 1) >= param.write.area->info.block_nums)
    {
        if (param.write.area == &area_apple)
        {
            mem_param_set(&area_banana, 0,
                          param.write.area, param.write.index);
        }
        else
        {
            mem_param_set(&area_apple, 0,
                          param.write.area, param.write.index);
        }
    }
    else
    {
        mem_param_set(param.write.area, param.write.index + 1,
                      param.write.area, param.write.index);
    }

    return words;
}

int mem_param_read(uint16_t offset, uint32_t *data, uint16_t words)
{
    int ret;
    uint16_t i;
    uint32_t writed;

    if (!mem_param_init_flg)
    {
        return -kMemParamUninitialized;
    }

    if (offset >= MEM_PARAM_WORDS)
    {
        return -kMemParamReadOffsetUnvalid;
    }
    words = MIN(words, MEM_PARAM_WORDS - offset);

    if (!param.read.area || (param.read.index < 0) ||
        (param.read.index >= param.read.area->info.block_nums))
    {
        return -kMemParamReadAreaUnvalid;
    }

    for (i = 0; i < words; i++)
    {
        if ((i == 0) || (((offset + i) % 32) == 0))
        {
            ret = fal_partition_read(param.read.area->part,
                                     (1 + (param.read.index * param.read.area->info.block_words) + 2 + MEM_PARAM_WORDS + ((offset + i) / 32)) * 4,
                                     (uint8_t *)&writed,
                                     4);
            if (ret < 0)
            {
                break;
            }
        }

        if (writed & (0x1 << ((offset + i) % 32)))
        {
            break;
        }
    }

    words = i;
    if (words)
    {
        ret = fal_partition_read(param.read.area->part,
                                 (1 + (param.read.index * param.read.area->info.block_words) + 2 + offset) * 4,
                                 (uint8_t *)data,
                                 words * 4);
        if (ret < 0)
        {
            return -kMemParamReadFailed;
        }
    }

    return words;
}
