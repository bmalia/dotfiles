#include "jsonrpc.hpp"

#include <qjsonarray.h>
#include <qjsondocument.h>
#include <qjsonobject.h>
#include <qjsonvalue.h>

namespace hematite::fount {

namespace {

QByteArray serializeCompactLine(const QJsonObject& obj) {
    QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    bytes.append('\n');
    return bytes;
}

QJsonObject makeEnvelope(qint64 id, const QString& method) {
    QJsonObject obj;
    obj.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("method"), method);
    return obj;
}

std::optional<qint64> extractNumericId(const QJsonObject& root) {
    const QJsonValue idVal = root.value(QStringLiteral("id"));
    if (idVal.isDouble()) {
        return static_cast<qint64>(idVal.toInteger());
    }
    return std::nullopt;
}

bool parseSearchResultItem(const QJsonObject& obj, SearchResultItem& out) {
    const QJsonValue idVal = obj.value(QStringLiteral("id"));
    const QJsonValue nameVal = obj.value(QStringLiteral("name"));
    const QJsonValue execVal = obj.value(QStringLiteral("exec"));
    if (!idVal.isString() || !nameVal.isString() || !execVal.isString()) {
        return false;
    }

    out.id = idVal.toString();
    out.name = nameVal.toString();

    const QJsonValue descVal = obj.value(QStringLiteral("description"));
    out.description = descVal.isString() ? descVal.toString() : QString();

    const QJsonValue iconVal = obj.value(QStringLiteral("icon"));
    out.icon = iconVal.isString() ? iconVal.toString() : QString();

    out.exec = execVal.toString();
    out.isCustomAction = obj.value(QStringLiteral("is_custom_action")).toBool(false);
    out.score = static_cast<quint32>(obj.value(QStringLiteral("score")).toInteger(0));

    out.matchedIndices.clear();
    const QJsonValue indicesVal = obj.value(QStringLiteral("matched_indices"));
    if (indicesVal.isArray()) {
        const QJsonArray arr = indicesVal.toArray();
        out.matchedIndices.reserve(arr.size());
        for (const QJsonValue& v : arr) {
            out.matchedIndices.append(static_cast<int>(v.toInteger(0)));
        }
    }
    return true;
}

} // namespace

QByteArray encodeSearchRequest(qint64 id, const QString& query, quint32 limit) {
    QJsonObject obj = makeEnvelope(id, QStringLiteral("search"));
    QJsonObject params;
    params.insert(QStringLiteral("query"), query);
    params.insert(QStringLiteral("limit"), static_cast<qint64>(limit));
    obj.insert(QStringLiteral("params"), params);
    return serializeCompactLine(obj);
}

QByteArray encodeExecRequest(qint64 id, const QString& entryId, bool execute) {
    QJsonObject obj = makeEnvelope(id, QStringLiteral("exec"));
    QJsonObject params;
    params.insert(QStringLiteral("id"), entryId);
    params.insert(QStringLiteral("execute"), execute);
    obj.insert(QStringLiteral("params"), params);
    return serializeCompactLine(obj);
}

QByteArray encodeReloadRequest(qint64 id) {
    return serializeCompactLine(makeEnvelope(id, QStringLiteral("reload")));
}

QByteArray encodePingRequest(qint64 id) {
    return serializeCompactLine(makeEnvelope(id, QStringLiteral("ping")));
}

std::optional<qint64> peekRpcResponseId(QByteArrayView line) {
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray::fromRawData(line.data(), line.size()),
        &parseErr
    );
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        return std::nullopt;
    }
    return extractNumericId(doc.object());
}

std::optional<DecodedRpcResponse> decodeRpcResponse(
    QByteArrayView line,
    std::optional<RpcMethod> expectedMethod,
    QString* errorOut
) {
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray::fromRawData(line.data(), line.size()),
        &parseErr
    );
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("JSON parse error: %1").arg(parseErr.errorString());
        }
        return std::nullopt;
    }

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("jsonrpc")).toString() != QStringLiteral("2.0")) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid or missing jsonrpc version");
        }
        return std::nullopt;
    }

    const std::optional<qint64> id = extractNumericId(root);

    // 1. Check for JSON-RPC error object
    const QJsonValue errVal = root.value(QStringLiteral("error"));
    if (errVal.isObject()) {
        const QJsonObject errObj = errVal.toObject();
        RpcErrorPayload errPayload;
        errPayload.code = errObj.value(QStringLiteral("code")).toInt(kErrInternalError);
        errPayload.message = errObj.value(QStringLiteral("message")).toString(QStringLiteral("Unknown RPC error"));
        return DecodedRpcResponse{ id, std::move(errPayload) };
    }

    // 2. Parse result field
    if (!root.contains(QStringLiteral("result"))) {
        if (errorOut) {
            *errorOut = QStringLiteral("JSON-RPC response missing both result and error");
        }
        return std::nullopt;
    }

    const QJsonValue resultVal = root.value(QStringLiteral("result"));

    auto decodeAsSearch = [&]() -> std::optional<DecodedRpcResponse> {
        if (!resultVal.isObject()) return std::nullopt;
        const QJsonObject obj = resultVal.toObject();
        if (!obj.contains(QStringLiteral("query")) || !obj.value(QStringLiteral("items")).isArray()) {
            return std::nullopt;
        }
        ResultsPayload res;
        res.query = obj.value(QStringLiteral("query")).toString();
        const QJsonArray itemsArr = obj.value(QStringLiteral("items")).toArray();
        res.items.reserve(itemsArr.size());
        for (const QJsonValue& itemVal : itemsArr) {
            if (!itemVal.isObject()) {
                if (errorOut) *errorOut = QStringLiteral("Invalid search result item");
                return std::nullopt;
            }
            SearchResultItem item;
            if (!parseSearchResultItem(itemVal.toObject(), item)) {
                if (errorOut) *errorOut = QStringLiteral("Malformed SearchResultWire object");
                return std::nullopt;
            }
            res.items.append(std::move(item));
        }
        return DecodedRpcResponse{ id, std::move(res) };
    };

    auto decodeAsExec = [&]() -> std::optional<DecodedRpcResponse> {
        if (!resultVal.isObject()) return std::nullopt;
        const QJsonObject obj = resultVal.toObject();
        if (!obj.contains(QStringLiteral("id")) || !obj.contains(QStringLiteral("success"))) {
            return std::nullopt;
        }
        LaunchedPayload launched;
        launched.id = obj.value(QStringLiteral("id")).toString();
        launched.success = obj.value(QStringLiteral("success")).toBool(false);
        return DecodedRpcResponse{ id, std::move(launched) };
    };

    auto decodeAsReload = [&]() -> std::optional<DecodedRpcResponse> {
        if (!resultVal.isObject()) return std::nullopt;
        const QJsonObject obj = resultVal.toObject();
        if (!obj.contains(QStringLiteral("count"))) {
            return std::nullopt;
        }
        ReloadedPayload reloaded;
        reloaded.count = static_cast<quint32>(obj.value(QStringLiteral("count")).toInteger(0));
        return DecodedRpcResponse{ id, std::move(reloaded) };
    };

    auto decodeAsPing = [&]() -> std::optional<DecodedRpcResponse> {
        if (resultVal.isString() && resultVal.toString() == QStringLiteral("pong")) {
            return DecodedRpcResponse{ id, PongPayload{} };
        }
        return std::nullopt;
    };

    if (expectedMethod.has_value()) {
        std::optional<DecodedRpcResponse> decoded;
        switch (*expectedMethod) {
        case RpcMethod::Search: decoded = decodeAsSearch(); break;
        case RpcMethod::Exec: decoded = decodeAsExec(); break;
        case RpcMethod::Reload: decoded = decodeAsReload(); break;
        case RpcMethod::Ping: decoded = decodeAsPing(); break;
        }
        if (!decoded.has_value() && errorOut && errorOut->isEmpty()) {
            *errorOut = QStringLiteral("JSON-RPC result did not match expected method payload");
        }
        return decoded;
    }

    // Fallback shape detection when expectedMethod is unknown
    if (auto r = decodeAsPing()) return r;
    if (auto r = decodeAsSearch()) return r;
    if (auto r = decodeAsExec()) return r;
    if (auto r = decodeAsReload()) return r;

    if (errorOut) {
        *errorOut = QStringLiteral("Unrecognized JSON-RPC result payload");
    }
    return std::nullopt;
}

} // namespace hematite::fount
