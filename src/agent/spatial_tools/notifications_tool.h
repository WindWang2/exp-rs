// src/agent/spatial_tools/notifications_tool.h — GOAL 02 WP-C: the read-only
// `spatial:notifications` surface over the notification center history.
// Lists alert history (source/severity/title/detail/time/acknowledged) with
// optional filters so an agent can diagnose "what happened on this machine"
// without any write path — the tool never appends, acknowledges or clears.
#pragma once

#include "spatial_tool.h"

namespace sicnu::agent::spatial_tools
{

class NotificationsTool : public SpatialTool
{
  public:
    std::string name() const override { return "spatial:notifications"; }
    std::string displayName() const override { return "List Notifications"; }
    std::string description() const override;
    std::vector<std::string> tags() const override;
    Json::Value inputSchema() const override;
    Json::Value outputSchema() const override;
    SpatialToolResult execute( const Json::Value &input ) override;
};

} // namespace sicnu::agent::spatial_tools
