#pragma once
#include <open62541/server.h>

// Experimental conservative defaults, not a measured RT load guarantee.
inline void ecmcOpcUaApplyLimits(UA_ServerConfig &config) {
  config.maxSessions = 8;
  config.maxSecureChannels = 16;
  config.maxNodesPerRead = 128;
  config.maxNodesPerBrowse = 128;
#ifdef UA_ENABLE_SUBSCRIPTIONS
  config.maxSubscriptions = 16;
  config.maxSubscriptionsPerSession = 4;
  config.maxMonitoredItems = 1024;
  config.maxMonitoredItemsPerSubscription = 256;
  config.samplingIntervalLimits.min = 100.0;
  config.publishingIntervalLimits.min = 100.0;
  config.queueSizeLimits.max = 4;
  config.maxNotificationsPerPublish = 256;
  config.maxPublishReqPerSession = 8;
  config.maxRetransmissionQueueSize = 16;
#endif
}
