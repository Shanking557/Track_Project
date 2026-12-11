#ifndef PARAM_H
#define PARAM_H

/**
 * @brief Track 参数持久化状态。
 */
typedef enum {
    PARAM_STATUS_OK = 0,
    PARAM_STATUS_DEFAULT,
    PARAM_STATUS_UNCHANGED,
    PARAM_STATUS_DATA_ERROR,
    PARAM_STATUS_FLASH_ERROR,
    PARAM_STATUS_CONTEXT_ERROR
} ParamStatus;

/**
 * @brief 初始化参数模块并将有效阈值加载到循迹驱动。
 * @return 参数初始化状态。
 * @retval PARAM_STATUS_OK 已加载有效的Flash参数。
 * @retval PARAM_STATUS_DEFAULT Flash为空或数据无效，已恢复并保存默认值。
 * @retval PARAM_STATUS_FLASH_ERROR Flash硬件初始化或写入失败，当前使用默认值。
 */
ParamStatus Param_init(void);

/**
 * @brief 保存当前八路循迹阈值。
 * @return 参数保存状态。
 * @note 只能在循迹停止后的任务或主循环上下文中调用。
 */
ParamStatus Param_save(void);

/**
 * @brief 恢复默认循迹阈值并写入 Flash。
 * @return 参数恢复状态。
 */
ParamStatus Param_reset(void);

/**
 * @brief 获取最近一次参数操作状态。
 * @return 最近一次 ParamStatus。
 */
ParamStatus Param_status(void);

#endif
