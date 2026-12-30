using Microsoft.AspNetCore.Identity.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Storage.ValueConversion;

namespace OnlineChat.Server;

public sealed class AppDbContext : IdentityDbContext<ChatUser>
{
    public AppDbContext(DbContextOptions<AppDbContext> options) : base(options)
    {
    }

    public DbSet<Conversation> Conversations => Set<Conversation>();
    public DbSet<ConversationMember> ConversationMembers => Set<ConversationMember>();
    public DbSet<Message> Messages => Set<Message>();

    protected override void OnModelCreating(ModelBuilder builder)
    {
        base.OnModelCreating(builder);

        builder.Entity<ChatUser>(entity =>
        {
            entity.Property(user => user.Username)
                .HasColumnName("PublicUsername")
                .HasMaxLength(32);
            entity.HasIndex(user => user.Username)
                .IsUnique();
            entity.HasIndex(user => user.NormalizedEmail)
                .IsUnique();
        });

        builder.Entity<ConversationMember>()
            .HasKey(member => new { member.ConversationId, member.UserId });

        builder.Entity<Conversation>()
            .HasIndex(conversation => new { conversation.UserLowId, conversation.UserHighId })
            .IsUnique();

        builder.Entity<ConversationMember>()
            .HasOne(member => member.Conversation)
            .WithMany(conversation => conversation.Members)
            .HasForeignKey(member => member.ConversationId)
            .OnDelete(DeleteBehavior.Cascade);

        builder.Entity<ConversationMember>()
            .HasOne(member => member.User)
            .WithMany()
            .HasForeignKey(member => member.UserId)
            .OnDelete(DeleteBehavior.Cascade);

        builder.Entity<Message>()
            .HasOne(message => message.Conversation)
            .WithMany(conversation => conversation.Messages)
            .HasForeignKey(message => message.ConversationId)
            .OnDelete(DeleteBehavior.Cascade);

        builder.Entity<Message>()
            .HasOne(message => message.Sender)
            .WithMany()
            .HasForeignKey(message => message.SenderId)
            .OnDelete(DeleteBehavior.Cascade);

        builder.Entity<Message>()
            .Property(message => message.Text)
            .HasMaxLength(4000);

        if (Database.IsSqlite())
        {
            var dateTimeOffsetConverter = new ValueConverter<DateTimeOffset, long>(
                value => value.UtcDateTime.Ticks,
                value => new DateTimeOffset(value, TimeSpan.Zero));
            foreach (var property in builder.Model.GetEntityTypes()
                .SelectMany(entity => entity.GetProperties())
                .Where(property => property.ClrType == typeof(DateTimeOffset)))
            {
                property.SetValueConverter(dateTimeOffsetConverter);
            }
        }
    }
}
