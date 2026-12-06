#include "http/staff_routes.hpp"
#include "auth/security.hpp"
#include "auth/staff.hpp"
#include "config.hpp"
#include "http/service_support.hpp"

namespace booktimer {
namespace {

using crow::HTTPMethod;
using crow::json::wvalue;

wvalue account_json(const staff::Account& account) {
    return wvalue{{"id", account.id}, {"role", account.role}, {"email", account.email}, {"fullName", account.name},
                  {"status", account.status}, {"createdAt", account.created_at}, {"revokedAt", http::nullable(account.revoked_at)}};
}

wvalue invitation_json(const staff::Invitation& invitation) {
    return wvalue{{"id", invitation.id}, {"email", invitation.email}, {"role", "provider"}, {"status", invitation.status},
                  {"createdBy", invitation.owner}, {"acceptedUserId", http::nullable_id(invitation.accepted_user)},
                  {"createdAt", invitation.created_at}, {"expiresAt", invitation.expires_at},
                  {"acceptedAt", http::nullable(invitation.accepted_at)}, {"revokedAt", http::nullable(invitation.revoked_at)}};
}

wvalue audit_json(const staff::Audit& audit) {
    return wvalue{{"id", audit.id}, {"actorUserId", audit.actor}, {"accountId", http::nullable_id(audit.account)},
                  {"invitationId", http::nullable_id(audit.invitation)}, {"action", audit.action},
                  {"reason", http::nullable(audit.reason)}, {"createdAt", audit.created_at}};
}

template <typename Entry, typename Json>
crow::response staff_page(const staff::Page<Entry>& result, http::Pagination paging, Json serialize) {
    wvalue::list rows;
    for (const auto& entry : result.entries) rows.push_back(serialize(entry));
    return http::page_response(std::move(rows), paging, result.total);
}

template <typename Action>
crow::response owner_request(const Config& config, const http::RequestOrigin& origin,
                             const crow::request& req, Action action) {
    return http::service_request(config, origin, req, auth::Access::owner, [&](const http::SessionRequest& session) {
        try {
            return action(session);
        } catch (const staff::Error& issue) {
            throw http::RequestError{issue.status, issue.code, issue.message};
        }
    });
}

staff::Change access_change(std::string_view action) {
    if (action == "DISABLE") return staff::Change::disable;
    if (action == "RESTORE") return staff::Change::restore;
    if (action == "REVOKE") return staff::Change::revoke;
    http::invalid("action", "Choose DISABLE, RESTORE or REVOKE.");
}

}

void add_staff_routes(crow::SimpleApp& app, const Config& config) {
    const http::RequestOrigin origin(config.port);
    CROW_ROUTE(app, "/api/owner/staff")([&config, origin](const crow::request& req) {
        return owner_request(config, origin, req, [&](const auto& session) {
            http::check_query(req, {"page", "pageSize"});
            const auto paging = http::paginate(req);
            return staff_page(staff::list_accounts(session.database, paging.size, paging.offset()), paging, account_json);
        });
    });
    CROW_ROUTE(app, "/api/owner/staff/invitations")([&config, origin](const crow::request& req) {
        return owner_request(config, origin, req, [&](const auto& session) {
            http::check_query(req, {"page", "pageSize", "status"});
            const auto paging = http::paginate(req);
            const auto status = http::query_value(req, "status");
            if (!status.empty() && status != "PENDING" && status != "EXPIRED" && status != "ACCEPTED" && status != "REVOKED") {
                http::invalid("status", "Choose a supported invitation status.");
            }
            return staff_page(staff::list_invitations(session.database, auth::now_seconds(), status, paging.size, paging.offset()),
                              paging, invitation_json);
        });
    });
    CROW_ROUTE(app, "/api/owner/staff/invitations").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req) {
            return owner_request(config, origin, req, [&](const auto& session) {
                const auto body = http::json_object(req, {"email"});
                const auto email = auth::normalize_email(http::string_field(body, "email"));
                if (email.empty()) http::invalid("email", "Enter a valid email address.");
                auto created = staff::invite(session.database, session.account.id, email, auth::now_seconds(),
                                             static_cast<std::int64_t>(config.invitation_hours) * 3600);
                auto response = http::success(wvalue{{"invitation", invitation_json(created.invitation)},
                                                     {"secret", std::move(created.secret)}}, 201);
                response.set_header("Referrer-Policy", "no-referrer");
                return response;
            });
        });
    CROW_ROUTE(app, "/api/owner/staff/invitations/<string>/revoke").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req, std::string id) {
            return owner_request(config, origin, req, [&](const auto& session) {
                const auto body = http::json_object(req, {"reason"});
                const auto reason = http::required_text(body, "reason", 400);
                return http::success(invitation_json(staff::revoke_invitation(session.database, session.account.id,
                    http::resource_id(id), auth::now_seconds(), reason)));
            });
        });
    CROW_ROUTE(app, "/api/owner/staff/<string>/access").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req, std::string id) {
            return owner_request(config, origin, req, [&](const auto& session) {
                const auto body = http::json_object(req, {"action", "reason"});
                const auto change = access_change(http::string_field(body, "action"));
                const auto reason = http::required_text(body, "reason", 400);
                return http::success(account_json(staff::change_access(session.database, session.account.id,
                    http::resource_id(id), change, reason)));
            });
        });
    CROW_ROUTE(app, "/api/owner/staff/audit")([&config, origin](const crow::request& req) {
        return owner_request(config, origin, req, [&](const auto& session) {
            http::check_query(req, {"page", "pageSize"});
            const auto paging = http::paginate(req);
            return staff_page(staff::list_audit(session.database, paging.size, paging.offset()), paging, audit_json);
        });
    });
}

const char* phase6f_allowed_methods(std::string_view path) {
    if (path == "/api/owner/staff/invitations") return "GET, HEAD, POST, OPTIONS";
    if (path == "/api/profile/notification-preferences") return "GET, HEAD, PATCH, OPTIONS";
    if (path == "/api/notifications/read-all" ||
        (path.starts_with("/api/notifications/") && path.ends_with("/read")) ||
        (path.starts_with("/api/owner/staff/") && (path.ends_with("/access") || path.ends_with("/revoke")))) return "POST, OPTIONS";
    return nullptr;
}

}
