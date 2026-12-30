using Microsoft.AspNetCore.Identity;

namespace OnlineChat.Server;

public sealed class ChatUser : IdentityUser
{
    public required string DisplayName { get; set; }
    public required string Username { get; set; }
    public DateTimeOffset CreatedAtUtc { get; set; } = DateTimeOffset.UtcNow;
}

public sealed class Conversation
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public string UserLowId { get; set; } = string.Empty;
    public string UserHighId { get; set; } = string.Empty;
    public DateTimeOffset CreatedAtUtc { get; set; } = DateTimeOffset.UtcNow;
    public ICollection<ConversationMember> Members { get; set; } = new List<ConversationMember>();
    public ICollection<Message> Messages { get; set; } = new List<Message>();
}

public sealed class ConversationMember
{
    public Guid ConversationId { get; set; }
    public string UserId { get; set; } = string.Empty;
    public Conversation? Conversation { get; set; }
    public ChatUser? User { get; set; }
}

public sealed class Message
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid ConversationId { get; set; }
    public string SenderId { get; set; } = string.Empty;
    public required string Text { get; set; }
    public DateTimeOffset SentAtUtc { get; set; } = DateTimeOffset.UtcNow;
    public Conversation? Conversation { get; set; }
    public ChatUser? Sender { get; set; }
}
