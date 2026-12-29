#pragma once

#include <QByteArray>
#include <QString>

#include "types.h"

namespace charging::data {

// 从 config/tariff.json 的 JSON 文本严格解析为 core 的 TariffConfig。
// 未知键、缺失键、类型错误、越界、时段缺口/重叠、重复节假日均返回 InvalidInput，
// message 用中文指出具体字段（例如 bands[0].rateCentsPerKwh）。
t06::Result<t06::TariffConfig> parseTariffConfig(const QByteArray &jsonText);

// 读取并解析 UTF-8 配置文件；文件不可读也返回 InvalidInput。
t06::Result<t06::TariffConfig> loadTariffConfig(const QString &filePath);

} // namespace charging::data
