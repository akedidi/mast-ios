# websocket.dll: the WebSocket Protocol Component: frames, messages and handshakes, whose bytes the program moves itself.
dll websocket.dll 0x196600000

module websocket websocket
WebSocketAbortHandle void(handle) implemented
WebSocketBeginClientHandshake i32(handle,ptr,u32,ptr,u32,ptr,u32,ptr,ptr) implemented
WebSocketBeginServerHandshake i32(handle,ptr,ptr,u32,ptr,u32,ptr,ptr) implemented
WebSocketCompleteAction void(handle,ptr,u32) implemented
WebSocketCreateClientHandle i32(ptr,u32,ptr) implemented
WebSocketCreateServerHandle i32(ptr,u32,ptr) implemented
WebSocketDeleteHandle void(handle) implemented
WebSocketEndClientHandshake i32(handle,ptr,u32,ptr,ptr,ptr) implemented
WebSocketEndServerHandshake i32(handle) implemented
WebSocketGetAction i32(handle,u32,ptr,ptr,ptr,ptr,ptr,ptr) implemented
WebSocketGetGlobalProperty i32(u32,ptr,ptr) implemented
WebSocketReceive i32(handle,ptr,ptr) implemented
WebSocketSend i32(handle,u32,ptr,ptr) implemented
