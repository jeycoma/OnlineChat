using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.SignalR;
using Microsoft.EntityFrameworkCore;
using System.Security.Claims;

namespace OnlineChat.Server;

[Authorize]
public sealed class ChatHub(AppDbContext db) : Hub
{
    public async Task JoinConversation(Guid conversationId)
    {
        var userId = Context.User?.FindFirstValue(ClaimTypes.NameIdentifier);
        if (string.IsNullOrEmpty(userId))
        {
            throw new HubException("Unauthorized.");
        }

        var isMember = await db.ConversationMembers
            .AnyAsync(member => member.ConversationId == conversationId && member.UserId == userId);
        if (!isMember)
        {
            throw new HubException("Conversation access denied.");
        }

        await Groups.AddToGroupAsync(Context.ConnectionId, ConversationGroup(conversationId));
    }

    public static string ConversationGroup(Guid conversationId) => $"conversation-{conversationId}";
}
